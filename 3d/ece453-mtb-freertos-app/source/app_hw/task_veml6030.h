/**
 * @file task_veml6030.h
 * @brief FreeRTOS task for the VEML6030 ambient light sensor.
 *
 * CLI commands:
 *   light        - read one ambient light sample (lux)
 *   start_light  - begin continuous printing (once per second)
 *   stop_light   - stop continuous printing
 *
 * Inter-task communication: commands sent via q_veml_req (Queue);
 * on-demand reads replied via q_veml_rsp (lux x100, or INT32_MIN on error).
 */
#ifndef __TASK_VEML6030_H__
#define __TASK_VEML6030_H__

#include "main.h"

typedef enum {
    VEML_CMD_READ  = 0,  /**< Return one reading via q_veml_rsp            */
    VEML_CMD_START = 1,  /**< Begin printing readings continuously      */
    VEML_CMD_STOP  = 2,  /**< Stop printing readings                    */
} veml_command_t;

typedef struct {
    veml_command_t command;
} veml_request_t;

extern QueueHandle_t q_veml_req;
/** Replies to VEML_CMD_READ: int32_t lux x100, or INT32_MIN on error */
extern QueueHandle_t q_veml_rsp;

/**
 * @brief Create the queue, register CLI commands and start the task.
 *        Requires i2c_init() first. Call before vTaskStartScheduler().
 */
void task_veml6030_init(void);

#endif /* __TASK_VEML6030_H__ */

