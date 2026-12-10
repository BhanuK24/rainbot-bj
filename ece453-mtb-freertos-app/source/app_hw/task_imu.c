/**
 * @file task_imu.c
 * @brief
 * LSM6DSM IMU driver: one hardware-management task, a request queue, an INT1
 * interrupt for motion detection, and a set of FreeRTOS CLI commands.
 *
 * CLI commands
 * ------------
 *   imu_whoami                  read WHO_AM_I (expect 0x6A)
 *   imu_read  <reg>             read one register   (reg = 1-2 hex digits)
 *   imu_write <reg> <val>       write one register  (hex digits)
 *   imu_accel                   accelerometer X Y Z in mg
 *   imu_gyro                    gyroscope X Y Z in dps
 *   imu_temp                    temperature in degrees C
 *   imu_odr <hz>                output data rate: 0 12 26 52 104 208 416 833 1660
 *   imu_motion <on [mg]|off|status>   motion (wake-up) interrupt on INT1
 *   imu_init                    soft reset and reconfigure the IMU
 *   imu_scan                    try every I2C address, list the ones that answer
 *   imu_addr <addr>             use a different 7-bit I2C address (hex), e.g. 6B
 *
 * IMPORTANT (console limitations):
 *  - task_console_rx() sends the CLI output to task_print(), which treats the
 *    string as a printf FORMAT string, so no '%' character may appear in any
 *    CLI output or help text.
 *  - task_debug_printf() truncates messages at DEBUG_MESSAGE_MAX_LEN (100)
 *    characters, so every CLI output string is kept well under that.
 *
 * Sensor settings used: accelerometer +/-2 g, gyroscope +/-250 dps, both at
 * 104 Hz (changeable with imu_odr).
 */
#include "task_imu.h"
#include "task_blackjack.h"
#include "task_servo.h"
#include <string.h>

/******************************************************************************/
/* Private macros                                                             */
/******************************************************************************/

/* The LSM6DSM needs about 35 ms after power-up before it can be accessed */
#define IMU_POWER_UP_MS 50u

#define IMU_QUEUE_LEN 8u
#define IMU_QUEUE_TIMEOUT_MS 100u
#define IMU_RSP_TIMEOUT_MS 5000u /* long enough for a full bus scan */

#define IMU_DEFAULT_ODR_HZ 104u
#define IMU_DEFAULT_MOTION_MG 125u
/* Shake warning, armed at boot. Raise the threshold if small taps trigger it
 * (1 LSB = 31.25 mg); 'imu_motion on <mg>' tries values without reflashing. */
#define IMU_SHAKE_THS_LSB 5u      /* ~150 mg */
#define IMU_SHAKE_POLL_MS 100u    /* also poll, in case INT1 isn't wired */
#define IMU_SHAKE_COOLDOWN_MS 3000u

/* Interrupt priority for the INT1 GPIO.  The handler calls a FreeRTOS "FromISR"
 * function, so this must NOT be numerically lower than
 * configLIBRARY_MAX_SYSCALL_INTERRUPT_PRIORITY.  3 is what the console UART
 * interrupt uses.                                                           */
#define IMU_INT_PRIORITY 3u

/* Wake-up threshold: 1 LSB = full scale / 64 = 2000 mg / 64 = 31.25 mg at +/-2 g.
 * The register is 6 bits wide. */
#define IMU_WK_THS_MAX 63u
#define IMU_WK_THS_MG_X100 3125u /* 31.25 mg per LSB, times 100 */

/* Sensitivities at the selected full scale */
#define IMU_ACCEL_UG_PER_LSB 61 /* 0.061 mg/LSB at +/-2 g */

#define IMU_STACK_SIZE (4u * configMINIMAL_STACK_SIZE)

/* Status codes returned by the PSoC I2C driver (the HAL passes them through) */
#define IMU_I2C_ERR_ADDR_NAK 0x00AA2004u  /* the slave did not acknowledge */
#define IMU_I2C_ERR_NOT_READY 0x00AA2002u /* bus left in a bad state       */

/* Helper for the register-sequence code below */
#define IMU_TRY(expr)                 \
    do                                \
    {                                 \
        r = (expr);                   \
        if (r != CY_RSLT_SUCCESS)     \
        {                             \
            *hal = r;                 \
            return IMU_ERR_I2C;       \
        }                             \
    } while (0)

/******************************************************************************/
/* Function declarations                                                      */
/******************************************************************************/
static void task_imu(void *param);

static BaseType_t cli_handler_imu_whoami(char *, size_t, const char *);
static BaseType_t cli_handler_imu_read(char *, size_t, const char *);
static BaseType_t cli_handler_imu_write(char *, size_t, const char *);
static BaseType_t cli_handler_imu_accel(char *, size_t, const char *);
static BaseType_t cli_handler_imu_gyro(char *, size_t, const char *);
static BaseType_t cli_handler_imu_temp(char *, size_t, const char *);
static BaseType_t cli_handler_imu_odr(char *, size_t, const char *);
static BaseType_t cli_handler_imu_motion(char *, size_t, const char *);
static BaseType_t cli_handler_imu_init(char *, size_t, const char *);
static BaseType_t cli_handler_imu_scan(char *, size_t, const char *);
static BaseType_t cli_handler_imu_addr(char *, size_t, const char *);

/******************************************************************************/
/* Global variables                                                           */
/******************************************************************************/
QueueHandle_t q_imu_req;         /* requests going to the IMU task            */
QueueHandle_t q_imu_rsp;         /* replies for the CLI handlers              */
EventGroupHandle_t imu_event_group;

/* Driver state.  Only the IMU task reads or writes these. */
static uint32_t s_odr_hz = IMU_DEFAULT_ODR_HZ;
static bool s_motion_on = false;
static uint8_t s_motion_thr = 0;
static uint32_t s_motion_events = 0;
static uint8_t s_addr = (uint8_t)IMU_I2C_ADDR; /* 7-bit address in use */

/* CLI command definitions.  They must stay valid forever, hence static const */
static const CLI_Command_Definition_t cmd_imu_whoami = {
    "imu_whoami",
    "\r\nimu_whoami\r\n   Read WHO_AM_I (expect 0x6A)\r\n",
    cli_handler_imu_whoami, 0};

static const CLI_Command_Definition_t cmd_imu_read = {
    "imu_read",
    "\r\nimu_read <reg>\r\n   Read a register (hex), e.g. imu_read 0F\r\n",
    cli_handler_imu_read, 1};

static const CLI_Command_Definition_t cmd_imu_write = {
    "imu_write",
    "\r\nimu_write <reg> <val>\r\n   Write a register (hex), e.g. imu_write 12 44\r\n",
    cli_handler_imu_write, 2};

static const CLI_Command_Definition_t cmd_imu_accel = {
    "imu_accel",
    "\r\nimu_accel\r\n   Accelerometer X Y Z in mg\r\n",
    cli_handler_imu_accel, 0};

static const CLI_Command_Definition_t cmd_imu_gyro = {
    "imu_gyro",
    "\r\nimu_gyro\r\n   Gyroscope X Y Z in dps\r\n",
    cli_handler_imu_gyro, 0};

static const CLI_Command_Definition_t cmd_imu_temp = {
    "imu_temp",
    "\r\nimu_temp\r\n   Temperature in degrees C\r\n",
    cli_handler_imu_temp, 0};

static const CLI_Command_Definition_t cmd_imu_odr = {
    "imu_odr",
    "\r\nimu_odr <hz>\r\n   Set data rate: 0 12 26 52 104 208 416 833 1660\r\n",
    cli_handler_imu_odr, 1};

static const CLI_Command_Definition_t cmd_imu_motion = {
    "imu_motion",
    "\r\nimu_motion <on [mg] | off | status>\r\n   Motion interrupt on INT1\r\n",
    cli_handler_imu_motion, -1};

static const CLI_Command_Definition_t cmd_imu_init = {
    "imu_init",
    "\r\nimu_init\r\n   Soft reset and reconfigure the IMU\r\n",
    cli_handler_imu_init, 0};

static const CLI_Command_Definition_t cmd_imu_scan = {
    "imu_scan",
    "\r\nimu_scan\r\n   List every I2C address that answers\r\n",
    cli_handler_imu_scan, 0};

static const CLI_Command_Definition_t cmd_imu_addr = {
    "imu_addr",
    "\r\nimu_addr <addr>\r\n   Use another I2C address (hex), e.g. imu_addr 6B\r\n",
    cli_handler_imu_addr, 1};

/******************************************************************************/
/* Low level register access                                                  */
/*                                                                            */
/* Two implementations: a simulated IMU (IMU_SIMULATE == 1) and the real I2C  */
/* driver.  Everything above this layer is identical for both.                */
/******************************************************************************/
#if IMU_SIMULATE

/* Fake register file.  Writes are stored so a read returns what was written.
 * The fake chip only answers at the default address, so imu_addr with a
 * different address shows what a NAK looks like. */
static uint8_t sim_regs[128];

static void sim_init(void)
{
    memset(sim_regs, 0, sizeof(sim_regs));
    sim_regs[IMU_REG_WHO_AM_I] = IMU_WHO_AM_I_VALUE;
    sim_regs[IMU_REG_CTRL3_C] = IMU_CTRL3_IF_INC; /* power-on default */

    /* Temperature raw 512 -> 25 + 512/256 = 27.00 C */
    sim_regs[IMU_REG_OUT_TEMP_L] = 0x00;
    sim_regs[IMU_REG_OUT_TEMP_L + 1] = 0x02;

    /* Gyro X = 12, Y = -8, Z = 4 counts */
    sim_regs[IMU_REG_OUTX_L_G + 0] = 0x0C;
    sim_regs[IMU_REG_OUTX_L_G + 1] = 0x00;
    sim_regs[IMU_REG_OUTX_L_G + 2] = 0xF8;
    sim_regs[IMU_REG_OUTX_L_G + 3] = 0xFF;
    sim_regs[IMU_REG_OUTX_L_G + 4] = 0x04;
    sim_regs[IMU_REG_OUTX_L_G + 5] = 0x00;

    /* Accel X = 0, Y = 0, Z = 16393 counts (about 1 g at +/-2 g) */
    sim_regs[IMU_REG_OUTX_L_XL + 4] = 0x09;
    sim_regs[IMU_REG_OUTX_L_XL + 5] = 0x40;
}

static cy_rslt_t imu_hw_read(uint8_t reg, uint8_t *buf, uint16_t len)
{
    uint16_t i;

    if (s_addr != (uint8_t)IMU_I2C_ADDR)
    {
        return IMU_I2C_ERR_ADDR_NAK;
    }

    for (i = 0; i < len; i++)
    {
        buf[i] = sim_regs[(reg + i) & 0x7Fu];
    }
    return CY_RSLT_SUCCESS;
}

static cy_rslt_t imu_hw_write(uint8_t reg, uint8_t value)
{
    if (s_addr != (uint8_t)IMU_I2C_ADDR)
    {
        return IMU_I2C_ERR_ADDR_NAK;
    }

    if (reg == IMU_REG_CTRL3_C)
    {
        value &= (uint8_t)~IMU_CTRL3_SW_RESET; /* self-clearing bit */
    }
    sim_regs[reg & 0x7Fu] = value;
    return CY_RSLT_SUCCESS;
}

/* Does anything answer at this address? (simulated: only the default one) */
static bool imu_hw_probe(uint8_t addr)
{
    return (addr == (uint8_t)IMU_I2C_ADDR);
}

#else /* real hardware */

/* I2C configuration used when the bus has to be re-created (same settings as
 * i2c_init() in i2c.c) */
static const cyhal_i2c_cfg_t imu_i2c_cfg =
    {
        CYHAL_I2C_MODE_MASTER,
        0, /* address is not used for master mode */
        I2C_MASTER_FREQUENCY};

/* Bus recovery.  After a failed transfer (for example a NAK on the address),
 * the PSoC I2C block can be left holding SCL low and then refuses every later
 * transfer.  Freeing and re-initializing the block releases the pins and
 * puts it back in its idle state.  The caller must hold Semaphore_I2C. */
static void imu_i2c_recover(void)
{
    cyhal_i2c_free(&i2c_master_obj);
    (void)cyhal_i2c_init(&i2c_master_obj, IMU_PIN_SDA, IMU_PIN_SCL, NULL);
    (void)cyhal_i2c_configure(&i2c_master_obj, &imu_i2c_cfg);
}

/* Read len bytes starting at register reg.  The register address is sent with
 * no stop condition, which produces a repeated start before the read (the same
 * method used in task_io_expander.c).  IF_INC (on by default) makes the IMU
 * auto-increment the address during the multi-byte read.                     */
static cy_rslt_t imu_hw_read(uint8_t reg, uint8_t *buf, uint16_t len)
{
    cy_rslt_t rslt;

    /* Other devices may share the I2C bus, so take the bus semaphore */
    xSemaphoreTake(Semaphore_I2C, portMAX_DELAY);

    rslt = cyhal_i2c_master_write(
        &i2c_master_obj,
        s_addr,
        &reg,
        1,
        0,      /* block until completed */
        false); /* no stop -> repeated start */

    if (rslt == CY_RSLT_SUCCESS)
    {
        rslt = cyhal_i2c_master_read(
            &i2c_master_obj,
            s_addr,
            buf,
            len,
            0,     /* block until completed */
            true); /* generate stop */
    }

    if (rslt != CY_RSLT_SUCCESS)
    {
        imu_i2c_recover();
    }

    xSemaphoreGive(Semaphore_I2C);
    return rslt;
}

static cy_rslt_t imu_hw_write(uint8_t reg, uint8_t value)
{
    cy_rslt_t rslt;
    uint8_t buf[2];

    buf[0] = reg;
    buf[1] = value;

    xSemaphoreTake(Semaphore_I2C, portMAX_DELAY);

    rslt = cyhal_i2c_master_write(
        &i2c_master_obj,
        s_addr,
        buf,
        2,
        0,
        true);

    if (rslt != CY_RSLT_SUCCESS)
    {
        imu_i2c_recover();
    }

    xSemaphoreGive(Semaphore_I2C);
    return rslt;
}

/* Does anything acknowledge this address?  A one byte read is used. */
static bool imu_hw_probe(uint8_t addr)
{
    cy_rslt_t rslt;
    uint8_t dummy = 0;

    xSemaphoreTake(Semaphore_I2C, portMAX_DELAY);

    rslt = cyhal_i2c_master_read(&i2c_master_obj, addr, &dummy, 1, 0, true);
    if (rslt != CY_RSLT_SUCCESS)
    {
        imu_i2c_recover();
    }

    xSemaphoreGive(Semaphore_I2C);
    return (rslt == CY_RSLT_SUCCESS);
}

#endif /* IMU_SIMULATE */

/* Try every valid 7-bit address and record the ones that answer */
static void imu_scan(imu_response_t *rsp)
{
    uint8_t addr;

    rsp->found_count = 0;
    for (addr = 0x08u; addr <= 0x77u; addr++)
    {
        if (imu_hw_probe(addr) && (rsp->found_count < IMU_SCAN_MAX))
        {
            rsp->found[rsp->found_count] = addr;
            rsp->found_count++;
        }
    }
}

/* Combine a low and high byte (LSB first) into a signed 16-bit value */
static int16_t imu_make_s16(uint8_t lo, uint8_t hi)
{
    return (int16_t)(((uint16_t)hi << 8) | lo);
}

/* Read three consecutive 16-bit axes (X, Y, Z) starting at reg */
static cy_rslt_t imu_read_axes(uint8_t reg, int16_t *x, int16_t *y, int16_t *z)
{
    uint8_t b[6];
    cy_rslt_t r = imu_hw_read(reg, b, sizeof(b));

    if (r == CY_RSLT_SUCCESS)
    {
        *x = imu_make_s16(b[0], b[1]);
        *y = imu_make_s16(b[2], b[3]);
        *z = imu_make_s16(b[4], b[5]);
    }
    return r;
}

/******************************************************************************/
/* IMU configuration                                                          */
/******************************************************************************/

/* Convert an output data rate in Hz to the 4-bit ODR code (Table 53 / 56).
 * Returns false if the rate is not supported. */
static bool imu_odr_to_code(uint32_t hz, uint8_t *code)
{
    static const struct
    {
        uint16_t hz;
        uint8_t code;
    } table[] = {
        {0, 0x0}, {12, 0x1}, {26, 0x2}, {52, 0x3}, {104, 0x4},
        {208, 0x5}, {416, 0x6}, {833, 0x7}, {1660, 0x8}};
    uint32_t i;

    for (i = 0; i < (sizeof(table) / sizeof(table[0])); i++)
    {
        if (table[i].hz == hz)
        {
            *code = table[i].code;
            return true;
        }
    }
    return false;
}

/* Write the accelerometer and gyroscope control registers for the data rate */
static imu_status_t imu_apply_odr(uint32_t hz, cy_rslt_t *hal)
{
    cy_rslt_t r;
    uint8_t code;

    if (!imu_odr_to_code(hz, &code))
    {
        return IMU_ERR_ARG;
    }

    IMU_TRY(imu_hw_write(IMU_REG_CTRL1_XL, (uint8_t)((code << 4) | IMU_FS_XL_2G)));
    IMU_TRY(imu_hw_write(IMU_REG_CTRL2_G, (uint8_t)((code << 4) | IMU_FS_G_250DPS)));

    s_odr_hz = hz;
    return IMU_OK;
}

/* Soft reset the IMU and apply the default configuration.  If the chip ID
 * is wrong the value that was read is returned in *id. */
static imu_status_t imu_reset_and_configure(cy_rslt_t *hal, uint8_t *id)
{
    cy_rslt_t r;
    uint8_t v = 0;
    uint32_t tries;

    *id = 0;
    *hal = CY_RSLT_SUCCESS;

    IMU_TRY(imu_hw_read(IMU_REG_WHO_AM_I, id, 1));
    if (*id != IMU_WHO_AM_I_VALUE)
    {
        return IMU_ERR_ID;
    }

    /* Software reset.  The bit clears itself when the reset is finished. */
    IMU_TRY(imu_hw_write(IMU_REG_CTRL3_C, IMU_CTRL3_SW_RESET));
    for (tries = 0; tries < 10; tries++)
    {
        vTaskDelay(1);
        IMU_TRY(imu_hw_read(IMU_REG_CTRL3_C, &v, 1));
        if ((v & IMU_CTRL3_SW_RESET) == 0)
        {
            break;
        }
    }

    /* Block data update + register auto-increment.  Interrupt pins keep their
     * default setting (push-pull, active high).                              */
    IMU_TRY(imu_hw_write(IMU_REG_CTRL3_C, IMU_CTRL3_BDU | IMU_CTRL3_IF_INC));

    /* All interrupt routing off until the user turns motion detection on */
    IMU_TRY(imu_hw_write(IMU_REG_INT1_CTRL, 0x00));
    IMU_TRY(imu_hw_write(IMU_REG_MD1_CFG, 0x00));
    IMU_TRY(imu_hw_write(IMU_REG_TAP_CFG, 0x00));

    s_motion_on = false;
    s_motion_thr = 0;

    return imu_apply_odr(IMU_DEFAULT_ODR_HZ, hal);
}

/* Turn the wake-up (motion) interrupt on INT1 on or off.
 * thr_lsb is the threshold in LSBs (1..63); 0 turns the interrupt off.
 * The slope filter (default) is used, so a steady 1 g of gravity does not
 * trigger the interrupt - only a CHANGE in acceleration (a bump or movement). */
static imu_status_t imu_set_motion(uint8_t thr_lsb, cy_rslt_t *hal)
{
    cy_rslt_t r;
    uint8_t src;

    *hal = CY_RSLT_SUCCESS;

    if (thr_lsb == 0)
    {
        IMU_TRY(imu_hw_write(IMU_REG_MD1_CFG, 0x00));
        IMU_TRY(imu_hw_write(IMU_REG_TAP_CFG, 0x00));
        s_motion_on = false;
        s_motion_thr = 0;
        return IMU_OK;
    }

    if (thr_lsb > IMU_WK_THS_MAX)
    {
        return IMU_ERR_ARG;
    }

    IMU_TRY(imu_hw_write(IMU_REG_WAKE_UP_THS, thr_lsb));
    IMU_TRY(imu_hw_write(IMU_REG_WAKE_UP_DUR, 0x00));
    IMU_TRY(imu_hw_write(IMU_REG_TAP_CFG, IMU_TAP_CFG_INT_EN | IMU_TAP_CFG_LIR));

    /* Reading WAKE_UP_SRC clears any stale latched event */
    IMU_TRY(imu_hw_read(IMU_REG_WAKE_UP_SRC, &src, 1));

    IMU_TRY(imu_hw_write(IMU_REG_MD1_CFG, IMU_MD1_INT1_WU));

    s_motion_on = true;
    s_motion_thr = thr_lsb;
    return IMU_OK;
}

/* Called by the IMU task when the INT1 interrupt handler posts an event */
static void imu_handle_int1(void)
{
    uint8_t src = 0;

    /* Reading WAKE_UP_SRC tells us what happened AND releases the latched pin */
    if (imu_hw_read(IMU_REG_WAKE_UP_SRC, &src, 1) != CY_RSLT_SUCCESS)
    {
        task_print_error("INT1 event but WAKE_UP_SRC read failed");
        return;
    }

    if ((src & IMU_WAKE_UP_SRC_WU_IA) != 0)
    {
        s_motion_events++;
        xEventGroupSetBits(imu_event_group, IMU_EVT_MOTION);
        task_print_info("Motion detected (WAKE_UP_SRC 0x%02X, event %lu)",
                        (unsigned)src, (unsigned long)s_motion_events);

        /* warn once per bump, and not for our own servos */
        static TickType_t last_warning = 0;
        TickType_t now = xTaskGetTickCount();
        if (!servo_moving() && (now - last_warning) >= pdMS_TO_TICKS(IMU_SHAKE_COOLDOWN_MS))
        {
            last_warning = now;
            blackjack_shake();
        }
    }
}

/******************************************************************************/
/* Interrupt handler for INT1 (real hardware only)                            */
/******************************************************************************/
#if !IMU_SIMULATE
static void imu_int1_isr(void *callback_arg, cyhal_gpio_event_t event)
{
    BaseType_t woken = pdFALSE;
    imu_request_t req;

    (void)callback_arg;
    (void)event;

    memset(&req, 0, sizeof(req));
    req.operation = IMU_OP_INT1_EVENT;
    req.return_queue = NULL;

    /* Hand the event to the IMU task through its request queue */
    xQueueSendFromISR(q_imu_req, &req, &woken);
    portYIELD_FROM_ISR(woken);
}

/* The callback data must stay valid while the callback is registered */
static cyhal_gpio_callback_data_t imu_int1_cb_data = {
    .callback = imu_int1_isr,
    .callback_arg = NULL};
#endif

/******************************************************************************/
/* The IMU hardware management task                                           */
/******************************************************************************/
static void task_imu(void *param)
{
    imu_request_t req;
    imu_response_t rsp;
    cy_rslt_t hal;
    uint8_t id;
    imu_status_t st;

    (void)param;

    /* Give the IMU time to power up, then configure it */
    vTaskDelay(pdMS_TO_TICKS(IMU_POWER_UP_MS));

#if IMU_SIMULATE
    task_print_warning("IMU is SIMULATED (IMU_SIMULATE = 1 in task_imu.h)");
#endif

    st = imu_reset_and_configure(&hal, &id);
    if (st == IMU_OK)
    {
        task_print_info("IMU ready (ID 0x%02X, %lu Hz)", (unsigned)id,
                        (unsigned long)s_odr_hz);
        if (imu_set_motion(IMU_SHAKE_THS_LSB, &hal) != IMU_OK)
            task_print_error("IMU shake detection failed to start");
    }
    else if (st == IMU_ERR_ID)
    {
        task_print_error("IMU wrong ID 0x%02X (want 0x6A)", (unsigned)id);
    }
    else
    {
        task_print_error("IMU no answer at 0x%02X (I2C 0x%08lX)", (unsigned)s_addr,
                         (unsigned long)hal);
    }

    for (;;)
    {
        /* The event is latched in the IMU, so polling cannot miss a bump */
        if (xQueueReceive(q_imu_req, &req, s_motion_on ? pdMS_TO_TICKS(IMU_SHAKE_POLL_MS)
                                                       : portMAX_DELAY) != pdPASS)
        {
            imu_handle_int1();
            continue;
        }

        /* An interrupt from the IMU has no reply */
        if (req.operation == IMU_OP_INT1_EVENT)
        {
            imu_handle_int1();
            continue;
        }

        memset(&rsp, 0, sizeof(rsp));
        rsp.operation = req.operation;
        rsp.status = IMU_OK;
        rsp.hal_rslt = CY_RSLT_SUCCESS;

        switch (req.operation)
        {
        case IMU_OP_READ_REG:
        {
            rsp.hal_rslt = imu_hw_read(req.reg, &rsp.value, 1);
            break;
        }

        case IMU_OP_WRITE_REG:
        {
            rsp.hal_rslt = imu_hw_write(req.reg, req.value);
#if IMU_SIMULATE
            task_print_info("SIM write reg 0x%02X = 0x%02X",
                            (unsigned)req.reg, (unsigned)req.value);
#endif
            break;
        }

        case IMU_OP_WHOAMI:
        {
            rsp.hal_rslt = imu_hw_read(IMU_REG_WHO_AM_I, &rsp.value, 1);
            if ((rsp.hal_rslt == CY_RSLT_SUCCESS) && (rsp.value != IMU_WHO_AM_I_VALUE))
            {
                rsp.status = IMU_ERR_ID;
            }
            break;
        }

        case IMU_OP_READ_ACCEL:
        {
            rsp.hal_rslt = imu_read_axes(IMU_REG_OUTX_L_XL, &rsp.x, &rsp.y, &rsp.z);
            break;
        }

        case IMU_OP_READ_GYRO:
        {
            rsp.hal_rslt = imu_read_axes(IMU_REG_OUTX_L_G, &rsp.x, &rsp.y, &rsp.z);
            break;
        }

        case IMU_OP_READ_TEMP:
        {
            uint8_t b[2];

            rsp.hal_rslt = imu_hw_read(IMU_REG_OUT_TEMP_L, b, sizeof(b));
            if (rsp.hal_rslt == CY_RSLT_SUCCESS)
            {
                rsp.x = imu_make_s16(b[0], b[1]);
            }
            break;
        }

        case IMU_OP_SET_ODR:
        {
            rsp.status = imu_apply_odr(req.arg, &rsp.hal_rslt);
            break;
        }

        case IMU_OP_SET_MOTION:
        {
            rsp.status = imu_set_motion((uint8_t)req.arg, &rsp.hal_rslt);
            break;
        }

        case IMU_OP_GET_MOTION:
        {
            rsp.value = s_motion_on ? 1u : 0u;
            rsp.x = (int16_t)s_motion_thr;
            rsp.count = s_motion_events;
            break;
        }

        case IMU_OP_INIT:
        {
            rsp.status = imu_reset_and_configure(&rsp.hal_rslt, &rsp.value);
            break;
        }

        case IMU_OP_SCAN:
        {
            imu_scan(&rsp);
            break;
        }

        case IMU_OP_SET_ADDR:
        {
            /* Switch to the new address and read WHO_AM_I to see if it answers */
            s_addr = (uint8_t)req.arg;
            rsp.hal_rslt = imu_hw_read(IMU_REG_WHO_AM_I, &rsp.value, 1);
            if ((rsp.hal_rslt == CY_RSLT_SUCCESS) && (rsp.value != IMU_WHO_AM_I_VALUE))
            {
                rsp.status = IMU_ERR_ID;
            }
            break;
        }

        default:
        {
            rsp.status = IMU_ERR_ARG;
            break;
        }
        }

        /* A failed register access is reported as an I2C error */
        if ((rsp.status == IMU_OK) && (rsp.hal_rslt != CY_RSLT_SUCCESS))
        {
            rsp.status = IMU_ERR_I2C;
        }

        if (req.return_queue != NULL)
        {
            xQueueSend(req.return_queue, &rsp, portMAX_DELAY);
        }
    }
}

/******************************************************************************/
/* CLI helpers                                                                */
/******************************************************************************/

/* Parse a 1 or 2 digit hex byte from a parameter that is NOT NUL terminated.
 * An optional 0x prefix is accepted. */
static bool imu_parse_hex8(const char *s, BaseType_t len, uint8_t *out)
{
    uint32_t value = 0;
    BaseType_t i;

    if ((s == NULL) || (len <= 0))
    {
        return false;
    }

    if ((len >= 2) && (s[0] == '0') && ((s[1] == 'x') || (s[1] == 'X')))
    {
        s += 2;
        len -= 2;
    }

    if ((len < 1) || (len > 2))
    {
        return false;
    }

    for (i = 0; i < len; i++)
    {
        char c = s[i];
        uint32_t d;

        if ((c >= '0') && (c <= '9'))
        {
            d = (uint32_t)(c - '0');
        }
        else if ((c >= 'a') && (c <= 'f'))
        {
            d = (uint32_t)(c - 'a') + 10u;
        }
        else if ((c >= 'A') && (c <= 'F'))
        {
            d = (uint32_t)(c - 'A') + 10u;
        }
        else
        {
            return false;
        }
        value = (value << 4) | d;
    }

    *out = (uint8_t)value;
    return true;
}

/* Parse an unsigned decimal number from a parameter that is NOT NUL terminated */
static bool imu_parse_uint(const char *s, BaseType_t len, uint32_t *out)
{
    uint32_t value = 0;
    BaseType_t i;

    /* At most 9 digits so the value cannot overflow 32 bits */
    if ((s == NULL) || (len <= 0) || (len > 9))
    {
        return false;
    }

    for (i = 0; i < len; i++)
    {
        if ((s[i] < '0') || (s[i] > '9'))
        {
            return false;
        }
        value = (value * 10u) + (uint32_t)(s[i] - '0');
    }

    *out = value;
    return true;
}

/* Convert raw accelerometer counts to mg (0.061 mg per count at +/-2 g),
 * rounded to the nearest mg.  Integer math only (no floating point printf). */
static long imu_counts_to_mg(int16_t raw)
{
    long v = (long)raw * IMU_ACCEL_UG_PER_LSB;

    return (v >= 0) ? ((v + 500) / 1000) : -(((-v) + 500) / 1000);
}

/* Format a value that is in hundredths, e.g. -1234 -> "-12.34" */
static void imu_fmt_centi(char *buf, size_t n, int32_t v)
{
    int32_t a = (v < 0) ? -v : v;

    snprintf(buf, n, "%s%ld.%02ld", (v < 0) ? "-" : "", (long)(a / 100), (long)(a % 100));
}

/* Send a request to the IMU task and wait for the reply.  On failure an error
 * message is written to the CLI buffer and false is returned. */
static bool imu_cli_request(
    char *pcWriteBuffer,
    size_t xWriteBufferLen,
    imu_request_t *req,
    imu_response_t *rsp)
{
    req->return_queue = q_imu_rsp;

    /* Throw away any stale reply from an earlier timed-out request */
    xQueueReset(q_imu_rsp);

    if ((xQueueSend(q_imu_req, req, pdMS_TO_TICKS(IMU_QUEUE_TIMEOUT_MS)) != pdPASS) ||
        (xQueueReceive(q_imu_rsp, rsp, pdMS_TO_TICKS(IMU_RSP_TIMEOUT_MS)) != pdPASS))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen, "\r\nIMU task not responding\r\n");
        return false;
    }

    if (rsp->status == IMU_ERR_ID)
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nWrong chip ID 0x%02X (expected 0x6A)\r\n", (unsigned)rsp->value);
        return false;
    }
    if (rsp->status == IMU_ERR_I2C)
    {
        if (rsp->hal_rslt == IMU_I2C_ERR_ADDR_NAK)
        {
            snprintf(pcWriteBuffer, xWriteBufferLen,
                     "\r\nNo ACK from 0x%02X: check power, wiring, SA0 (I2C 0x%08lX)\r\n",
                     (unsigned)s_addr, (unsigned long)rsp->hal_rslt);
        }
        else
        {
            snprintf(pcWriteBuffer, xWriteBufferLen,
                     "\r\nIMU I2C error 0x%08lX\r\n", (unsigned long)rsp->hal_rslt);
        }
        return false;
    }
    if (rsp->status == IMU_ERR_ARG)
    {
        snprintf(pcWriteBuffer, xWriteBufferLen, "\r\nIMU rejected the argument\r\n");
        return false;
    }

    return true;
}

/******************************************************************************/
/* CLI handlers                                                               */
/*                                                                            */
/* Each handler returns pdFALSE because it produces a single output string.   */
/******************************************************************************/

static BaseType_t cli_handler_imu_whoami(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    imu_request_t req;
    imu_response_t rsp;

    (void)pcCommandString;
    configASSERT(pcWriteBuffer);
    memset(pcWriteBuffer, 0x00, xWriteBufferLen);
    memset(&req, 0, sizeof(req));

    req.operation = IMU_OP_WHOAMI;
    if (imu_cli_request(pcWriteBuffer, xWriteBufferLen, &req, &rsp))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nWHO_AM_I = 0x%02X (expected 0x6A) OK\r\n", (unsigned)rsp.value);
    }
    return pdFALSE;
}

static BaseType_t cli_handler_imu_read(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    imu_request_t req;
    imu_response_t rsp;
    const char *p1;
    BaseType_t len1 = 0;
    uint8_t reg;

    configASSERT(pcWriteBuffer);
    memset(pcWriteBuffer, 0x00, xWriteBufferLen);
    memset(&req, 0, sizeof(req));

    p1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len1);
    if (!imu_parse_hex8(p1, len1, &reg) || (reg > 0x7Fu))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nUsage: imu_read <reg 00-7F in hex>\r\n");
        return pdFALSE;
    }

    req.operation = IMU_OP_READ_REG;
    req.reg = reg;
    if (imu_cli_request(pcWriteBuffer, xWriteBufferLen, &req, &rsp))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nreg 0x%02X = 0x%02X\r\n", (unsigned)reg, (unsigned)rsp.value);
    }
    return pdFALSE;
}

static BaseType_t cli_handler_imu_write(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    imu_request_t req;
    imu_response_t rsp;
    const char *p1;
    const char *p2;
    BaseType_t len1 = 0;
    BaseType_t len2 = 0;
    uint8_t reg;
    uint8_t val;

    configASSERT(pcWriteBuffer);
    memset(pcWriteBuffer, 0x00, xWriteBufferLen);
    memset(&req, 0, sizeof(req));

    p1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len1);
    p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len2);
    if (!imu_parse_hex8(p1, len1, &reg) || (reg > 0x7Fu) ||
        !imu_parse_hex8(p2, len2, &val))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nUsage: imu_write <reg 00-7F> <val 00-FF> (hex)\r\n");
        return pdFALSE;
    }

    req.operation = IMU_OP_WRITE_REG;
    req.reg = reg;
    req.value = val;
    if (imu_cli_request(pcWriteBuffer, xWriteBufferLen, &req, &rsp))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nwrote 0x%02X to reg 0x%02X\r\n", (unsigned)val, (unsigned)reg);
    }
    return pdFALSE;
}

static BaseType_t cli_handler_imu_accel(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    imu_request_t req;
    imu_response_t rsp;

    (void)pcCommandString;
    configASSERT(pcWriteBuffer);
    memset(pcWriteBuffer, 0x00, xWriteBufferLen);
    memset(&req, 0, sizeof(req));

    req.operation = IMU_OP_READ_ACCEL;
    if (imu_cli_request(pcWriteBuffer, xWriteBufferLen, &req, &rsp))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nAccel mg  X: %ld  Y: %ld  Z: %ld\r\n",
                 imu_counts_to_mg(rsp.x),
                 imu_counts_to_mg(rsp.y),
                 imu_counts_to_mg(rsp.z));
    }
    return pdFALSE;
}

static BaseType_t cli_handler_imu_gyro(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    imu_request_t req;
    imu_response_t rsp;
    char sx[16];
    char sy[16];
    char sz[16];

    (void)pcCommandString;
    configASSERT(pcWriteBuffer);
    memset(pcWriteBuffer, 0x00, xWriteBufferLen);
    memset(&req, 0, sizeof(req));

    req.operation = IMU_OP_READ_GYRO;
    if (imu_cli_request(pcWriteBuffer, xWriteBufferLen, &req, &rsp))
    {
        /* 8.75 mdps per count at +/-250 dps = 0.875 hundredths of a dps = 7/8 */
        imu_fmt_centi(sx, sizeof(sx), ((int32_t)rsp.x * 7) / 8);
        imu_fmt_centi(sy, sizeof(sy), ((int32_t)rsp.y * 7) / 8);
        imu_fmt_centi(sz, sizeof(sz), ((int32_t)rsp.z * 7) / 8);

        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nGyro dps  X: %s  Y: %s  Z: %s\r\n", sx, sy, sz);
    }
    return pdFALSE;
}

static BaseType_t cli_handler_imu_temp(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    imu_request_t req;
    imu_response_t rsp;
    char st[16];

    (void)pcCommandString;
    configASSERT(pcWriteBuffer);
    memset(pcWriteBuffer, 0x00, xWriteBufferLen);
    memset(&req, 0, sizeof(req));

    req.operation = IMU_OP_READ_TEMP;
    if (imu_cli_request(pcWriteBuffer, xWriteBufferLen, &req, &rsp))
    {
        /* 256 counts per degree, 0 counts = 25 C.  In hundredths of a degree:
         * 2500 + counts * 100 / 256 = 2500 + counts * 25 / 64               */
        imu_fmt_centi(st, sizeof(st), 2500 + (((int32_t)rsp.x * 25) / 64));

        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nTemp: %s C (absolute error up to 15 C)\r\n", st);
    }
    return pdFALSE;
}

static BaseType_t cli_handler_imu_odr(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    imu_request_t req;
    imu_response_t rsp;
    const char *p1;
    BaseType_t len1 = 0;
    uint32_t hz = 0;
    uint8_t code;

    configASSERT(pcWriteBuffer);
    memset(pcWriteBuffer, 0x00, xWriteBufferLen);
    memset(&req, 0, sizeof(req));

    p1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len1);
    if (!imu_parse_uint(p1, len1, &hz) || !imu_odr_to_code(hz, &code))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nUsage: imu_odr <0|12|26|52|104|208|416|833|1660>\r\n");
        return pdFALSE;
    }

    req.operation = IMU_OP_SET_ODR;
    req.arg = hz;
    if (imu_cli_request(pcWriteBuffer, xWriteBufferLen, &req, &rsp))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nODR set to %lu Hz\r\n", (unsigned long)hz);
    }
    return pdFALSE;
}

static BaseType_t cli_handler_imu_motion(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    imu_request_t req;
    imu_response_t rsp;
    const char *p1;
    const char *p2;
    const char *p3;
    BaseType_t len1 = 0;
    BaseType_t len2 = 0;
    BaseType_t len3 = 0;
    uint32_t mg = IMU_DEFAULT_MOTION_MG;
    uint32_t thr;

    configASSERT(pcWriteBuffer);
    memset(pcWriteBuffer, 0x00, xWriteBufferLen);
    memset(&req, 0, sizeof(req));

    p1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len1);
    p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len2);
    p3 = FreeRTOS_CLIGetParameter(pcCommandString, 3, &len3);

    if ((p1 == NULL) || (p3 != NULL))
    {
        /* falls through to the usage message below */
    }
    else if ((len1 == 3) && (strncmp(p1, "off", 3) == 0) && (p2 == NULL))
    {
        req.operation = IMU_OP_SET_MOTION;
        req.arg = 0;
        if (imu_cli_request(pcWriteBuffer, xWriteBufferLen, &req, &rsp))
        {
            snprintf(pcWriteBuffer, xWriteBufferLen, "\r\nMotion detection off\r\n");
        }
        return pdFALSE;
    }
    else if ((len1 == 6) && (strncmp(p1, "status", 6) == 0) && (p2 == NULL))
    {
        req.operation = IMU_OP_GET_MOTION;
        if (imu_cli_request(pcWriteBuffer, xWriteBufferLen, &req, &rsp))
        {
            snprintf(pcWriteBuffer, xWriteBufferLen,
                     "\r\nMotion %s, threshold %lu mg, events %lu\r\n",
                     (rsp.value != 0) ? "on" : "off",
                     (unsigned long)(((uint32_t)rsp.x * IMU_WK_THS_MG_X100) / 100u),
                     (unsigned long)rsp.count);
        }
        return pdFALSE;
    }
    else if ((len1 == 2) && (strncmp(p1, "on", 2) == 0))
    {
        if ((p2 == NULL) || imu_parse_uint(p2, len2, &mg))
        {
            /* Convert mg to LSBs (31.25 mg each), rounding to the nearest */
            thr = ((mg * 100u) + (IMU_WK_THS_MG_X100 / 2u)) / IMU_WK_THS_MG_X100;
            if (thr < 1u)
            {
                thr = 1u;
            }
            if (thr > IMU_WK_THS_MAX)
            {
                thr = IMU_WK_THS_MAX;
            }

            req.operation = IMU_OP_SET_MOTION;
            req.arg = thr;
            if (imu_cli_request(pcWriteBuffer, xWriteBufferLen, &req, &rsp))
            {
                snprintf(pcWriteBuffer, xWriteBufferLen,
                         "\r\nMotion on, threshold about %lu mg\r\n",
                         (unsigned long)((thr * IMU_WK_THS_MG_X100) / 100u));
            }
            return pdFALSE;
        }
    }

    snprintf(pcWriteBuffer, xWriteBufferLen,
             "\r\nUsage: imu_motion <on [mg] | off | status>\r\n");
    return pdFALSE;
}

static BaseType_t cli_handler_imu_init(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    imu_request_t req;
    imu_response_t rsp;

    (void)pcCommandString;
    configASSERT(pcWriteBuffer);
    memset(pcWriteBuffer, 0x00, xWriteBufferLen);
    memset(&req, 0, sizeof(req));

    req.operation = IMU_OP_INIT;
    if (imu_cli_request(pcWriteBuffer, xWriteBufferLen, &req, &rsp))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nIMU reset and configured, ID 0x%02X\r\n", (unsigned)rsp.value);
    }
    return pdFALSE;
}

static BaseType_t cli_handler_imu_scan(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    imu_request_t req;
    imu_response_t rsp;
    size_t used;
    uint8_t i;

    (void)pcCommandString;
    configASSERT(pcWriteBuffer);
    memset(pcWriteBuffer, 0x00, xWriteBufferLen);
    memset(&req, 0, sizeof(req));

    req.operation = IMU_OP_SCAN;
    if (imu_cli_request(pcWriteBuffer, xWriteBufferLen, &req, &rsp))
    {
        if (rsp.found_count == 0)
        {
            snprintf(pcWriteBuffer, xWriteBufferLen,
                     "\r\nNo I2C device answered (0x08 - 0x77)\r\n");
        }
        else
        {
            used = (size_t)snprintf(pcWriteBuffer, xWriteBufferLen, "\r\nI2C devices:");
            for (i = 0; (i < rsp.found_count) && (used < xWriteBufferLen); i++)
            {
                used += (size_t)snprintf(pcWriteBuffer + used, xWriteBufferLen - used,
                                         " 0x%02X", (unsigned)rsp.found[i]);
            }
            if (used < xWriteBufferLen)
            {
                snprintf(pcWriteBuffer + used, xWriteBufferLen - used, "\r\n");
            }
        }
    }
    return pdFALSE;
}

static BaseType_t cli_handler_imu_addr(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    imu_request_t req;
    imu_response_t rsp;
    const char *p1;
    BaseType_t len1 = 0;
    uint8_t addr;

    configASSERT(pcWriteBuffer);
    memset(pcWriteBuffer, 0x00, xWriteBufferLen);
    memset(&req, 0, sizeof(req));

    p1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len1);
    if (!imu_parse_hex8(p1, len1, &addr) || (addr < 0x08u) || (addr > 0x77u))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nUsage: imu_addr <7-bit address 08-77, hex>\r\n");
        return pdFALSE;
    }

    req.operation = IMU_OP_SET_ADDR;
    req.arg = addr;
    if (imu_cli_request(pcWriteBuffer, xWriteBufferLen, &req, &rsp))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nUsing 0x%02X, WHO_AM_I = 0x%02X. Run imu_init to configure.\r\n",
                 (unsigned)addr, (unsigned)rsp.value);
    }
    return pdFALSE;
}

/******************************************************************************/
/* Public functions                                                           */
/******************************************************************************/
BaseType_t imu_wait_for_motion(TickType_t ticks_to_wait)
{
    EventBits_t bits;

    bits = xEventGroupWaitBits(
        imu_event_group,
        IMU_EVT_MOTION,
        pdTRUE,  /* clear the bit on exit */
        pdFALSE,
        ticks_to_wait);

    return ((bits & IMU_EVT_MOTION) != 0) ? pdTRUE : pdFALSE;
}

void task_imu_init(void)
{
    /* Queues and event group first: the interrupt handler uses them */
    q_imu_req = xQueueCreate(IMU_QUEUE_LEN, sizeof(imu_request_t));
    q_imu_rsp = xQueueCreate(1, sizeof(imu_response_t));
    imu_event_group = xEventGroupCreate();

    configASSERT(q_imu_req != NULL);
    configASSERT(q_imu_rsp != NULL);
    configASSERT(imu_event_group != NULL);

#if IMU_SIMULATE
    sim_init();
#else
    {
        cy_rslt_t rslt;

        /* INT1 is a push-pull, active-high output on the IMU.  The pull-down
         * keeps the input low if the module is not plugged in. */
        rslt = cyhal_gpio_init(
            IMU_PIN_INT1,
            CYHAL_GPIO_DIR_INPUT,
            CYHAL_GPIO_DRIVE_PULLDOWN,
            false);
        CY_ASSERT(CY_RSLT_SUCCESS == rslt);

        cyhal_gpio_register_callback(IMU_PIN_INT1, &imu_int1_cb_data);
        cyhal_gpio_enable_event(
            IMU_PIN_INT1,
            CYHAL_GPIO_IRQ_RISE,
            IMU_INT_PRIORITY,
            true);

        (void)rslt; /* avoids an unused warning when CY_ASSERT is compiled out */
    }
#endif

    /* Register the CLI commands */
    FreeRTOS_CLIRegisterCommand(&cmd_imu_whoami);
    FreeRTOS_CLIRegisterCommand(&cmd_imu_read);
    FreeRTOS_CLIRegisterCommand(&cmd_imu_write);
    FreeRTOS_CLIRegisterCommand(&cmd_imu_accel);
    FreeRTOS_CLIRegisterCommand(&cmd_imu_gyro);
    FreeRTOS_CLIRegisterCommand(&cmd_imu_temp);
    FreeRTOS_CLIRegisterCommand(&cmd_imu_odr);
    FreeRTOS_CLIRegisterCommand(&cmd_imu_motion);
    FreeRTOS_CLIRegisterCommand(&cmd_imu_init);
    FreeRTOS_CLIRegisterCommand(&cmd_imu_scan);
    FreeRTOS_CLIRegisterCommand(&cmd_imu_addr);

    /* Create the task that owns the IMU */
    xTaskCreate(
        task_imu,
        "Task_IMU",
        IMU_STACK_SIZE,
        NULL,
        configMAX_PRIORITIES - 6,
        NULL);
}
