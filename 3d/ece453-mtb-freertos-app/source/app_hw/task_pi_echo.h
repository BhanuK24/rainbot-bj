/**
 * @file task_pi_echo.h
 * @brief Demo: print whatever the Pi sends on its UART to the console.
 * Owns the same UART pins as task_pi_uart, so use one or the other.
 */
#ifndef __TASK_PI_ECHO_H__
#define __TASK_PI_ECHO_H__

#include "task_pi_uart.h" /* PI_UART_* pins/baud */

void task_pi_echo_init(void);

#endif
