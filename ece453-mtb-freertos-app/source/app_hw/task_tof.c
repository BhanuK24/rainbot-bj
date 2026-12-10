/**
 * @file task_tof.c
 * @brief FreeRTOS hardware management task for the VL53LX Time-of-Flight sensor.
 *
 * CLI commands and inter-task communication:
 *
 *   start_tof  ──[q_tof_req: TOF_CMD_START]──►  task_tof  (enables auto-print)
 *   stop_tof   ──[q_tof_req: TOF_CMD_STOP] ──►  task_tof  (disables auto-print)
 *   tof        ──[q_tof_req: TOF_CMD_READ] ──►  task_tof
 *              ◄──[xTaskNotify: distance_mm]──   task_tof
 *
 * No global variables are used for inter-task data transfer.
 */
#include "task_tof.h"
#include "i2c.h"
#include "ece453_pins.h"
#include "task_console.h"

/* VL53LX ST BareDriver API */
#include "vl53lx_api.h"
#include "vl53lx_platform.h"
#include "vl53lx_platform_init.h"

/******************************************************************************/
/* Defines                                                                    */
/******************************************************************************/
#define TOF_I2C_ADDRESS      (0x29u)              /* 7-bit address (0x52 >> 1) */
#define TOF_TIMING_BUDGET_US (50000u)             /* 50 ms measurement budget  */
#define TOF_TASK_STACK_SIZE  (4096u)              /* ST driver uses deep stack  */
#define TOF_TASK_PRIORITY    (configMAX_PRIORITIES - 5)
#define TOF_REQ_QUEUE_LEN    (4u)                 /* max pending CLI requests  */
#define TOF_RESP_TIMEOUT_MS  (500u)               /* tof read response timeout */
#define TOF_POLL_INTERVAL_MS (1000u)              /* task loop / print rate    */

/******************************************************************************/
/* Global Variables                                                           */
/******************************************************************************/

/* VL53LX device handle — only accessed by task_tof */
static VL53LX_Dev_t tof_dev;

/**
 * Request queue: CLI handlers send tof_request_t here;
 * the hardware task receives and acts on each command.
 */
QueueHandle_t q_tof_req;

/******************************************************************************/
/* CLI Command Definitions                                                    */
/******************************************************************************/

/* Forward-declared only for the CLI definition structs below */
static BaseType_t cli_handler_tof_monitor(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t cli_handler_tof_read(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);

static const CLI_Command_Definition_t xTofStart =
{
    "start_tof",
    "\r\nstart_tof\r\n"
    "  Begin continuous Time-of-Flight distance monitoring.\r\n",
    cli_handler_tof_monitor,
    0
};

static const CLI_Command_Definition_t xTofStop =
{
    "stop_tof",
    "\r\nstop_tof\r\n"
    "  Stop continuous Time-of-Flight distance monitoring.\r\n",
    cli_handler_tof_monitor,
    0
};

static const CLI_Command_Definition_t xTofRead =
{
    "tof",
    "\r\ntof\r\n"
    "  Read the current Time-of-Flight distance (single sample).\r\n",
    cli_handler_tof_read,
    0
};

/******************************************************************************/
/* CLI Handlers                                                                */
/******************************************************************************/

/**
 * @brief Shared handler for start_tof and stop_tof.
 *        Detects which command was typed from pcCommandString and sends
 *        the appropriate TOF_CMD_START or TOF_CMD_STOP to q_tof_req.
 */
static BaseType_t cli_handler_tof_monitor(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    memset(pcWriteBuffer, 0, xWriteBufferLen);

    /* Determine command from the first word of the command string */
    bool start = (strncmp(pcCommandString, "start_tof", 9) == 0);

    tof_request_t req = {
        .command          = start ? TOF_CMD_START : TOF_CMD_STOP,
        .requesting_task  = NULL   /* no response needed */
    };

    if (xQueueSendToBack(q_tof_req, &req, pdMS_TO_TICKS(100)) != pdTRUE)
    {
        snprintf(pcWriteBuffer, xWriteBufferLen, "TOF: Queue full.\r\n");
    }
    else
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 start ? "TOF monitoring started.\r\n"
                       : "TOF monitoring stopped.\r\n");
    }
    return pdFALSE;
}

/**
 * @brief Handler for the "tof" command — requests one distance reading
 *        from the hardware task via q_tof_req and waits for the response
 *        via Task Notification.
 */
static BaseType_t cli_handler_tof_read(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    (void)pcCommandString;
    memset(pcWriteBuffer, 0, xWriteBufferLen);

    tof_request_t req = {
        .command         = TOF_CMD_READ,
        .requesting_task = xTaskGetCurrentTaskHandle()
    };

    xTaskNotifyStateClear(NULL);

    if (xQueueSendToBack(q_tof_req, &req, pdMS_TO_TICKS(100)) != pdTRUE)
    {
        snprintf(pcWriteBuffer, xWriteBufferLen, "TOF: Queue full.\r\n");
        return pdFALSE;
    }

    uint32_t raw = 0;
    if (xTaskNotifyWait(0, 0, &raw, pdMS_TO_TICKS(TOF_RESP_TIMEOUT_MS)) != pdTRUE)
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "TOF: Timeout (sensor initializing or not connected)\r\n");
        return pdFALSE;
    }

    int32_t dist = (int32_t)raw;
    snprintf(pcWriteBuffer, xWriteBufferLen,
             dist < 0 ? "TOF: No valid reading yet.\r\n"
                      : "TOF Distance: %ld mm\r\n", dist);
    return pdFALSE;
}

/******************************************************************************/
/* Hardware Management Task                                                   */
/******************************************************************************/

/**
 * @brief FreeRTOS hardware management task.
 *
 * Initializes the VL53LX sensor, then loops at TOF_POLL_INTERVAL_MS:
 *  1. Checks q_tof_req for commands (non-blocking):
 *       TOF_CMD_START → enable auto-print
 *       TOF_CMD_STOP  → disable auto-print
 *       TOF_CMD_READ  → notify requesting task with current distance
 *  2. Polls sensor; on valid measurement updates cache and optionally prints.
 */
static void task_tof(void *param)
{
    (void)param;

    VL53LX_Error status;
    int32_t last_distance_mm = -1;
    bool    monitoring        = false;

    /* Set up device struct */
    tof_dev.i2c       = &i2c_master_obj;   /* shared I2C (init'd by i2c_init) */
    tof_dev.pin_sda   = MOD_0_PIN_I2C_SDA; /* P10_1                           */
    tof_dev.pin_scl   = MOD_0_PIN_I2C_SCL; /* P10_0                           */
    tof_dev.pin_xshut = MOD_0_PIN_IO_0;    /* P5_4 — driven by platform layer  */

    /* Platform init: sequences XSHUT and verifies I2C comms */
    status = VL53LX_platform_init(&tof_dev, TOF_I2C_ADDRESS, 0, 0);
    if (status != VL53LX_ERROR_NONE)
    {
        task_print_info("[TOF] platform_init failed: %d\r\n", status);
        vTaskDelete(NULL); return;
    }

    task_print_info("[TOF] Waiting for sensor boot...\r\n");
    status = VL53LX_WaitDeviceBooted(&tof_dev);
    if (status != VL53LX_ERROR_NONE)
    {
        task_print_info("[TOF] WaitDeviceBooted failed: %d\r\n", status);
        vTaskDelete(NULL); return;
    }
    task_print_info("[TOF] Sensor booted.\r\n");

    status = VL53LX_DataInit(&tof_dev);
    if (status != VL53LX_ERROR_NONE)
    {
        task_print_info("[TOF] DataInit failed: %d\r\n", status);
        vTaskDelete(NULL); return;
    }

    status = VL53LX_SetDistanceMode(&tof_dev, VL53LX_DISTANCEMODE_LONG);
    if (status != VL53LX_ERROR_NONE)
    {
        task_print_info("[TOF] SetDistanceMode failed: %d\r\n", status);
        vTaskDelete(NULL); return;
    }

    status = VL53LX_SetMeasurementTimingBudgetMicroSeconds(
        &tof_dev, TOF_TIMING_BUDGET_US);
    if (status != VL53LX_ERROR_NONE)
    {
        task_print_info("[TOF] SetTimingBudget failed: %d\r\n", status);
        vTaskDelete(NULL); return;
    }

    task_print_info("[TOF] Ready. Use 'start_tof' to begin monitoring.\r\n");

    /* Main loop */
    for (;;)
    {
        /* Wait for a CLI command; times out after the poll interval so the
         * sensor is still polled periodically when no commands arrive. */
        tof_request_t request;
        if (xQueueReceive(q_tof_req, &request,
                          pdMS_TO_TICKS(TOF_POLL_INTERVAL_MS)) == pdTRUE)
        {
            switch (request.command)
            {
                case TOF_CMD_START:
                    if (!monitoring)
                    {
                        monitoring = true;
                        xSemaphoreTake(Semaphore_I2C, portMAX_DELAY);
                        VL53LX_StartMeasurement(&tof_dev);
                        xSemaphoreGive(Semaphore_I2C);
                    }
                    break;

                case TOF_CMD_STOP:
                    if (monitoring)
                    {
                        monitoring = false;
                        xSemaphoreTake(Semaphore_I2C, portMAX_DELAY);
                        VL53LX_StopMeasurement(&tof_dev);
                        xSemaphoreGive(Semaphore_I2C);
                    }
                    break;

                case TOF_CMD_READ:
                    xTaskNotify(request.requesting_task,
                                (uint32_t)last_distance_mm,
                                eSetValueWithOverwrite);
                    break;

                default:
                    break;
            }
        }

        /* Poll sensor for a new measurement — only when monitoring is active */
        if (monitoring)
        {
            uint8_t data_ready = 0;

            xSemaphoreTake(Semaphore_I2C, portMAX_DELAY);
            status = VL53LX_GetMeasurementDataReady(&tof_dev, &data_ready);

            if (status == VL53LX_ERROR_NONE && data_ready)
            {
                VL53LX_MultiRangingData_t data;
                if (VL53LX_GetMultiRangingData(&tof_dev, &data) == VL53LX_ERROR_NONE
                    && data.RangeData[0].RangeStatus == 0)
                {
                    last_distance_mm = data.RangeData[0].RangeMilliMeter;
                    task_print_info("[TOF] Distance: %ld mm\r\n",
                                    last_distance_mm);
                }
                VL53LX_ClearInterruptAndStartMeasurement(&tof_dev);
            }
            xSemaphoreGive(Semaphore_I2C);
        }
    }
}

/******************************************************************************/
/* Public Function Definitions                                                */
/******************************************************************************/

void task_tof_init(void)
{
    q_tof_req = xQueueCreate(TOF_REQ_QUEUE_LEN, sizeof(tof_request_t));
    CY_ASSERT(q_tof_req != NULL);

    FreeRTOS_CLIRegisterCommand(&xTofStart);
    FreeRTOS_CLIRegisterCommand(&xTofStop);
    FreeRTOS_CLIRegisterCommand(&xTofRead);

    xTaskCreate(task_tof, "Task_TOF", TOF_TASK_STACK_SIZE,
                NULL, TOF_TASK_PRIORITY, NULL);
}
