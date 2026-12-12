/**
 * @file task_tof.h
 * @brief FreeRTOS task for the VL53LX Time-of-Flight distance sensor.
 *
 * CLI commands:
 *   start_tof  — begin continuous distance monitoring (prints every ~500 ms)
 *   stop_tof   — stop continuous monitoring
 *   tof        — read one distance sample on demand
 *
 * Inter-task communication: all commands sent via q_tof_req (Queue);
 * on-demand reads replied via Task Notification.
 */

#ifndef __TASK_TOF_H__
#define __TASK_TOF_H__

#include "main.h"

/** Commands the CLI can send to the ToF hardware task via q_tof_req */
typedef enum {
    TOF_CMD_READ  = 0,  /**< Return one reading via Task Notification */
    TOF_CMD_START = 1,  /**< Begin printing readings continuously      */
    TOF_CMD_STOP  = 2,  /**< Stop printing readings                    */
} tof_command_t;

/**
 * @brief Message sent to the ToF hardware task via q_tof_req.
 *        requesting_task is only used for TOF_CMD_READ responses.
 */
typedef struct {
    tof_command_t command;
    TaskHandle_t  requesting_task;
} tof_request_t;

/** Queue used to send commands to the ToF hardware task */
extern QueueHandle_t q_tof_req;

/**
 * @brief Create the request queue, register CLI commands,
 *        and start the ToF FreeRTOS hardware management task.
 *        Requires i2c_init() to have been called first.
 *        Call before vTaskStartScheduler().
 */
void task_tof_init(void);

#endif /* __TASK_TOF_H__ */
