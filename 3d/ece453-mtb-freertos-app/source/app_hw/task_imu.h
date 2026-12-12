/**
 * @file task_imu.h
 * @brief
 * Driver for the LSM6DSM 6-axis IMU (accelerometer + gyroscope) on the custom
 * IMU mezzanine module.  The IMU is wired in "Mode 1" (plain I2C slave).
 *
 * Software structure (same pattern as task_io_expander / task_blink):
 *  - One hardware-management task (task_imu) owns the sensor.
 *  - Every other task, including the CLI handlers, sends requests to the
 *    q_imu_req queue and (optionally) gets the answer back on a return queue.
 *  - The INT1 pin interrupt sends an event message into the same queue, so
 *    nothing ever polls a global variable.
 *  - Other tasks can wait for motion with imu_wait_for_motion(), which uses a
 *    FreeRTOS event group.
 */
#ifndef __TASK_IMU_H__
#define __TASK_IMU_H__

#include "main.h"
#include "task_console.h"
#include "i2c.h"
#include "ece453_pins.h"

/******************************************************************************/
/* Build configuration                                                        */
/******************************************************************************/

/* 1 = simulated IMU.  No I2C traffic is generated, reads return fixed values
 *     and writes are echoed to the console with task_print_info().  Use this
 *     until the module is assembled.
 * 0 = real hardware.  Set this to 0 once the board is plugged in.           */
#define IMU_SIMULATE 0

/* Which module site the IMU board is plugged into: 0 or 1.
 * The audio driver already uses Module Site 1 (DAC on P9_6), so the IMU
 * defaults to Module Site 0.                                                 */
#define IMU_SITE_NUM 1

#if IMU_SITE_NUM == 0
#define IMU_MODULE_SITE MODULE_SITE_0
#define IMU_PIN_SCL MOD_0_PIN_I2C_SCL /* P10_0 */
#define IMU_PIN_SDA MOD_0_PIN_I2C_SDA /* P10_1 */
#define IMU_PIN_INT1 MOD_0_PIN_IO_0 /* P5_4 */
#define IMU_PIN_INT2 MOD_0_PIN_IO_1 /* P5_5 (not used by this driver)        */
#elif IMU_SITE_NUM == 1
#define IMU_MODULE_SITE MODULE_SITE_1
#define IMU_PIN_SCL MOD_1_PIN_I2C_SCL /* P9_0 */
#define IMU_PIN_SDA MOD_1_PIN_I2C_SDA /* P9_1 */
#define IMU_PIN_INT1 MOD_1_PIN_IO_0 /* P9_4 */
/* NOTE: ece453_pins.h lists MOD_1_PIN_IO_1 as P9_5, but the carrier board file
 * connects the Module 1 IO_1 net to P9_6 (the DAC pin).  This driver does not
 * use INT2, so it does not matter here.  Verify before using INT2 on site 1. */
#define IMU_PIN_INT2 MOD_1_PIN_DAC
#else
#error "IMU_SITE_NUM must be 0 or 1"
#endif

/* Default 7-bit I2C address: SA0 (pin 1) is tied to GND on the module -> 0x6A.
 * It can be changed at run time with the CLI command imu_addr.              */
#define IMU_I2C_ADDR 0x6Au

/******************************************************************************/
/* LSM6DSM registers and bit fields (from the LSM6DSM datasheet)              */
/******************************************************************************/
#define IMU_REG_INT1_CTRL 0x0Du
#define IMU_REG_WHO_AM_I 0x0Fu
#define IMU_REG_CTRL1_XL 0x10u
#define IMU_REG_CTRL2_G 0x11u
#define IMU_REG_CTRL3_C 0x12u
#define IMU_REG_WAKE_UP_SRC 0x1Bu
#define IMU_REG_STATUS 0x1Eu
#define IMU_REG_OUT_TEMP_L 0x20u
#define IMU_REG_OUTX_L_G 0x22u
#define IMU_REG_OUTX_L_XL 0x28u
#define IMU_REG_TAP_CFG 0x58u
#define IMU_REG_WAKE_UP_THS 0x5Bu
#define IMU_REG_WAKE_UP_DUR 0x5Cu
#define IMU_REG_MD1_CFG 0x5Eu

#define IMU_WHO_AM_I_VALUE 0x6Au

#define IMU_CTRL3_SW_RESET 0x01u /* soft reset, self clearing              */
#define IMU_CTRL3_IF_INC 0x04u   /* auto-increment register address        */
#define IMU_CTRL3_BDU 0x40u      /* block data update (no torn 16-bit reads) */

#define IMU_FS_XL_2G 0x00u   /* CTRL1_XL FS_XL[1:0] = 00 -> +/-2 g         */
#define IMU_FS_G_250DPS 0x00u /* CTRL2_G FS_G[1:0] = 00 -> +/-250 dps      */

#define IMU_TAP_CFG_INT_EN 0x80u /* INTERRUPTS_ENABLE                       */
#define IMU_TAP_CFG_LIR 0x01u    /* latched interrupt                       */
#define IMU_MD1_INT1_WU 0x20u    /* route the wake-up (motion) event to INT1 */
#define IMU_WAKE_UP_SRC_WU_IA 0x08u

/******************************************************************************/
/* Messages                                                                   */
/******************************************************************************/
typedef enum
{
    IMU_OP_READ_REG = 0,
    IMU_OP_WRITE_REG,
    IMU_OP_WHOAMI,
    IMU_OP_READ_ACCEL,
    IMU_OP_READ_GYRO,
    IMU_OP_READ_TEMP,
    IMU_OP_SET_ODR,
    IMU_OP_SET_MOTION,
    IMU_OP_GET_MOTION,
    IMU_OP_INIT,
    IMU_OP_SCAN,     /* try every I2C address and report which ones answer */
    IMU_OP_SET_ADDR, /* change the I2C address used for the IMU            */
    IMU_OP_INT1_EVENT /* sent by the INT1 interrupt handler */
} imu_operation_t;

typedef enum
{
    IMU_OK = 0,
    IMU_ERR_I2C,
    IMU_ERR_ID,
    IMU_ERR_ARG
} imu_status_t;

/* Maximum number of responding addresses reported by a bus scan */
#define IMU_SCAN_MAX 12u

typedef struct
{
    imu_operation_t operation;
    uint8_t reg;   /* READ_REG / WRITE_REG                                  */
    uint8_t value; /* WRITE_REG                                             */
    uint32_t arg;  /* SET_ODR: Hz.  SET_MOTION: threshold in LSB (0 = off)  */
    QueueHandle_t return_queue; /* NULL if the sender does not want a reply */
} imu_request_t;

typedef struct
{
    imu_operation_t operation;
    imu_status_t status;
    cy_rslt_t hal_rslt; /* HAL result when status == IMU_ERR_I2C             */
    uint8_t value;      /* register value, or chip ID                        */
    int16_t x;          /* raw sensor counts (x also holds raw temperature)  */
    int16_t y;
    int16_t z;
    uint32_t count;     /* GET_MOTION: number of motion events seen          */
    uint8_t found[IMU_SCAN_MAX]; /* SCAN: addresses that acknowledged        */
    uint8_t found_count;         /* SCAN: number of entries in found[]       */
} imu_response_t;

/******************************************************************************/
/* Public API                                                                 */
/******************************************************************************/

/* Set by the IMU task every time a motion interrupt is received */
#define IMU_EVT_MOTION (1u << 0)

extern QueueHandle_t q_imu_req;
extern QueueHandle_t q_imu_rsp;
extern EventGroupHandle_t imu_event_group;

/* Call once from main() AFTER i2c_init(IMU_MODULE_SITE) and BEFORE
 * vTaskStartScheduler().                                                     */
void task_imu_init(void);

/* Block until the IMU reports motion (or the timeout expires).  The event bit
 * is cleared when it is returned.  Returns pdTRUE if motion was detected.
 * Motion detection must be enabled first (CLI: imu_motion on).               */
BaseType_t imu_wait_for_motion(TickType_t ticks_to_wait);

#endif
