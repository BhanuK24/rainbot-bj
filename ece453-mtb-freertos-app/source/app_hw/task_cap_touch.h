#ifndef TASK_CAP_TOUCH_H
#define TASK_CAP_TOUCH_H

#include "main.h"

typedef enum
{
    CAP_TOUCH_OFF = 0,
    CAP_TOUCH_ON,
    CAP_TOUCH_STATUS,
    CAP_TOUCH_SHOW_COUNT
} cap_touch_message_type_t;

typedef struct
{
    cap_touch_message_type_t type;
    uint8_t channel; /* 1..14 for CAP_TOUCH_SHOW_COUNT; unused otherwise. */
} cap_touch_message_t;

/* Queue items are cap_touch_message_t. */
extern QueueHandle_t q_cap_touch;

/* Call after task_console_init() and i2c_init(MODULE_SITE_1). */
void task_cap_touch_init(void);

#endif
