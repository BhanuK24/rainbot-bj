/**
 * @file task_veml6030.c
 * @brief FreeRTOS hardware management task for the VEML6030 light sensor.
 *
 *   light        --[q_veml_req: VEML_CMD_READ]--> task_veml6030
 *                <--[q_veml_rsp: lux x100]-------
 *   start_light  --[q_veml_req: VEML_CMD_START]-> (enables auto-print)
 *   stop_light   --[q_veml_req: VEML_CMD_STOP]--> (disables auto-print)
 */
#include "task_veml6030.h"
#include "veml6030.h"
#include "task_console.h"
#include "FreeRTOS_CLI.h"
#include <stdio.h>
#include <string.h>

#define VEML_TASK_STACK_SIZE  (512u)
#define VEML_TASK_PRIORITY    (configMAX_PRIORITIES - 5)
#define VEML_REQ_QUEUE_LEN    (4u)
#define VEML_RESP_TIMEOUT_MS  (500u)
#define VEML_POLL_INTERVAL_MS (1000u)
#define VEML_READ_ERROR       (INT32_MIN)

QueueHandle_t q_veml_req;
QueueHandle_t q_veml_rsp;

/* ---------------- CLI ---------------- */

static BaseType_t cli_handler_light_monitor(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);
static BaseType_t cli_handler_light_read(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString);

static const CLI_Command_Definition_t xLightStart =
{
    "start_light",
    "\r\nstart_light\r\n  Begin continuous ambient light monitoring.\r\n",
    cli_handler_light_monitor, 0
};

static const CLI_Command_Definition_t xLightStop =
{
    "stop_light",
    "\r\nstop_light\r\n  Stop continuous ambient light monitoring.\r\n",
    cli_handler_light_monitor, 0
};

static const CLI_Command_Definition_t xLightRead =
{
    "light",
    "\r\nlight\r\n  Read the ambient light level (lux).\r\n",
    cli_handler_light_read, 0
};

static BaseType_t cli_handler_light_monitor(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    memset(pcWriteBuffer, 0, xWriteBufferLen);
    bool start = (strncmp(pcCommandString, "start_light", 11) == 0);

    veml_request_t req = {
        .command = start ? VEML_CMD_START : VEML_CMD_STOP
    };

    if (xQueueSendToBack(q_veml_req, &req, pdMS_TO_TICKS(100)) != pdTRUE)
    {
        snprintf(pcWriteBuffer, xWriteBufferLen, "VEML6030: Queue full.\r\n");
    }
    else
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 start ? "Light monitoring started.\r\n"
                       : "Light monitoring stopped.\r\n");
    }
    return pdFALSE;
}

static BaseType_t cli_handler_light_read(
    char *pcWriteBuffer, size_t xWriteBufferLen, const char *pcCommandString)
{
    (void)pcCommandString;
    memset(pcWriteBuffer, 0, xWriteBufferLen);

    veml_request_t req = { .command = VEML_CMD_READ };

    /* Discard any stale reply from a previously timed-out request */
    xQueueReset(q_veml_rsp);

    if (xQueueSendToBack(q_veml_req, &req, pdMS_TO_TICKS(100)) != pdTRUE)
    {
        snprintf(pcWriteBuffer, xWriteBufferLen, "VEML6030: Queue full.\r\n");
        return pdFALSE;
    }

    int32_t centi = 0;
    if (xQueueReceive(q_veml_rsp, &centi, pdMS_TO_TICKS(VEML_RESP_TIMEOUT_MS)) != pdTRUE)
    {
        snprintf(pcWriteBuffer, xWriteBufferLen, "VEML6030: Timeout.\r\n");
        return pdFALSE;
    }

    if (centi == VEML_READ_ERROR)
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "VEML6030: I2C error (check wiring/address).\r\n");
    }
    else
    {
        /* printf may lack %f support; print integer + 2 decimals */
        snprintf(pcWriteBuffer, xWriteBufferLen, "Light: %ld.%02ld lux\r\n",
                 (long)(centi / 100), (long)(centi % 100));
    }
    return pdFALSE;
}

/* ---------------- Hardware task ---------------- */

/** Read the sensor; returns lux x100, or VEML_READ_ERROR. */
static int32_t veml_sample(void)
{
    float lux;
    if (veml6030_read_lux(&lux) != CY_RSLT_SUCCESS)
    {
        return VEML_READ_ERROR;
    }
    return (int32_t)(lux * 100.0f);
}

static void task_veml6030(void *param)
{
    (void)param;

    bool monitoring = false;

    if (veml6030_init() != CY_RSLT_SUCCESS)
    {
        task_print_info("[VEML] init failed (check wiring/address); "
                        "will retry on read.\r\n");
    }
    else
    {
        task_print_info("[VEML] Ready. Use 'light' or 'start_light'.\r\n");
    }

    for (;;)
    {
        veml_request_t request;
        if (xQueueReceive(q_veml_req, &request,
                          pdMS_TO_TICKS(VEML_POLL_INTERVAL_MS)) == pdTRUE)
        {
            switch (request.command)
            {
                case VEML_CMD_START: monitoring = true;  break;
                case VEML_CMD_STOP:  monitoring = false; break;
                case VEML_CMD_READ:
                {
                    int32_t centi = veml_sample();
                    xQueueSend(q_veml_rsp, &centi, 0);
                    break;
                }
                default: break;
            }
        }

        if (monitoring)
        {
            int32_t centi = veml_sample();
            if (centi == VEML_READ_ERROR)
            {
                task_print_info("[VEML] I2C error\r\n");
            }
            else
            {
                task_print_info("[VEML] Light: %ld.%02ld lux\r\n",
                                (long)(centi / 100), (long)(centi % 100));
            }
        }
    }
}

/* ---------------- Public ---------------- */

void task_veml6030_init(void)
{
    q_veml_req = xQueueCreate(VEML_REQ_QUEUE_LEN, sizeof(veml_request_t));
    q_veml_rsp = xQueueCreate(1, sizeof(int32_t));
    CY_ASSERT(q_veml_req != NULL && q_veml_rsp != NULL);

    FreeRTOS_CLIRegisterCommand(&xLightStart);
    FreeRTOS_CLIRegisterCommand(&xLightStop);
    FreeRTOS_CLIRegisterCommand(&xLightRead);

    xTaskCreate(task_veml6030, "Task_VEML", VEML_TASK_STACK_SIZE,
                NULL, VEML_TASK_PRIORITY, NULL);
}

