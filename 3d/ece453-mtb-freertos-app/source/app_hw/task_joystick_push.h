#ifndef __TASK_JOYSTICK_PUSH_H__
#define __TASK_JOYSTICK_PUSH_H__
#include "main.h"
#include "joystick.h"
#include <complex.h>

extern QueueHandle_t Queue_Joystick_Press;

void task_joystick_push(void *arg);
bool task_joystick_get_press();


bool task_joystick_push_init(void);

#endif