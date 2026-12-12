/**
 * @file task_servo.h
 * @brief
 * Hobby servo (MG90S) driver for three channels.  Each channel is a 50 Hz PWM
 * signal (20 ms period) whose pulse width sets the angle:
 *
 *      500 us  ~ 0 degrees        1500 us ~ 90 degrees (center)
 *     2500 us  ~ 180 degrees
 *
 * The servos are NOT powered from the PSoC.  They need their own 5 V supply
 * (bench supply or the power board) with its GND tied to the PSoC GND.
 */
#ifndef __TASK_SERVO_H__
#define __TASK_SERVO_H__

#include <stdbool.h>
#include <stdint.h>
#include "main.h"
#include "ece453_pins.h"

/******************************************************************************/
/* Hardware configuration                                                     */
/******************************************************************************/

#define SERVO_NUM_CHANNELS 3u

/* TEST PINS.  Check in the ModusToolbox Device Configurator (Pins tab) that
 * each pin has a TCPWM option.  If a channel cannot be set up, the CLI reports
 * it and the other channels still work: just change the pin here. */
#define SERVO_PIN_1 P12_7
#define SERVO_PIN_2 P12_6
#define SERVO_PIN_3 P0_5

/******************************************************************************/
/* Signal configuration                                                       */
/******************************************************************************/

/* 50 Hz frame */
#define SERVO_PERIOD_US 20000u

/* Pulse widths the CLI will accept.  The MG90S spec is 500 - 2500 us, but the
 * real mechanical range is often a little smaller.  Start inside these limits
 * and widen them only if the servo moves freely without buzzing. */
#define SERVO_PULSE_MIN_US 600u
#define SERVO_PULSE_MAX_US 2400u

/* Pulse used for 'servo <ch> center' and at start-up */
#define SERVO_PULSE_CENTER_US 1500u

/* Time 'servo <ch> shake' waits at each end; raise if it turns back early */
#define SERVO_SHAKE_MS 500u

/* 'servo stand' speed: pulse change per 20 ms period.  MG90S full speed is
 * about 120 us per period (0.1 s per 60 deg), so 72 is about 60 percent. */
#define SERVO_STAND_STEP_US 72u
#define SERVO_HIT_STEP_US   48u /* about 40 percent */
#define SERVO_DOUBLE_STEP_US 72u /* about 60 percent */
#define SERVO_SPLIT_STEP_US 90u /* about 75 percent */

/******************************************************************************/
/* Public API                                                                 */
/******************************************************************************/

/* The blackjack gestures, same moves as 'servo hit|stand|double|split' */
typedef enum
{
    SERVO_GESTURE_HIT,
    SERVO_GESTURE_STAND,
    SERVO_GESTURE_DOUBLE,
    SERVO_GESTURE_SPLIT
} servo_gesture_t;

/* Queue a gesture; they play one at a time, in order.  Never blocks; safe from
 * any task (not an ISR).  Returns false if the queue is full. */
bool servo_gesture(servo_gesture_t gesture);

/* True while a gesture is playing or just finished (the board is vibrating). */
bool servo_moving(void);

/* Call once from main() before vTaskStartScheduler().  Registers the CLI
 * command, centers all servos and starts the gesture task. */
void task_servo_init(void);

/* channel is 1 .. SERVO_NUM_CHANNELS.  Return true if the signal was updated. */
bool servo_set_pulse_us(uint32_t channel, uint32_t pulse_us);
bool servo_off(uint32_t channel);

#endif
