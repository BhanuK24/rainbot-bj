#ifndef __TASK_JOYSTICK_H__
#define __TASK_JOYSTICK_H__
#include "main.h"
#include "joystick.h"
#include <complex.h>

extern QueueHandle_t Queue_Joystick;

void task_joystick(void *arg);
joystick_position_t task_joystick_get_pos();


bool task_joystick_init(void);

#endif