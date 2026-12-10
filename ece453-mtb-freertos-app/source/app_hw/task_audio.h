/**
 * @file task_audio.h
 * @brief
 * Audio amplifier driver.  The PSoC 6 DAC (P9_6) produces an analog sine wave
 * that is fed to the IN_P input of the class-D amplifier (TAS54x1-Q1).
 *
 * Frequency is set by stepping through a sine lookup table with a phase
 * accumulator; volume is set by scaling every table value before it is
 * written to the DAC.  A hardware timer interrupt writes one DAC sample every
 * 1 / AUDIO_SAMPLE_RATE_HZ seconds.
 */
#ifndef __TASK_AUDIO_H__
#define __TASK_AUDIO_H__

#include <stdbool.h>
#include <stdint.h>
#include "main.h"
#include "ece453_pins.h"

/******************************************************************************/
/* Hardware configuration                                                     */
/******************************************************************************/

/* P9_6 is the only DAC-capable pin on the PSoC 6 (Module Site 1) */
#define AUDIO_DAC_PIN MOD_1_PIN_DAC

/* OPTIONAL: if the amplifier's MUTE and STANDBY pins are wired to GPIOs on your
 * board, uncomment these and set the pins.  Leave them commented out if the
 * pins are strapped in hardware.
 *
 *   MUTE     is active-HIGH  -> the driver holds it LOW (not muted)
 *   STANDBY  is active-LOW   -> the driver drives it HIGH (amplifier on)
 */
// #define AUDIO_PIN_MUTE        MOD_1_PIN_IO_1
// #define AUDIO_PIN_STANDBY_N   MOD_1_PIN_IO_0

/* After STANDBY is released the amplifier runs its load diagnostics (about
 * 229 ms) before it starts passing audio. */
#define AUDIO_AMP_STARTUP_MS 300u

/******************************************************************************/
/* Sample generation configuration                                            */
/******************************************************************************/

/* The timer runs at 1 MHz and fires every 20 counts -> exactly 50 kHz.
 * (1 MHz divides evenly out of the peripheral clock, so the sample rate and
 * therefore the pitch are exact.) */
#define AUDIO_TIMER_FREQ_HZ      1000000u
#define AUDIO_TIMER_PERIOD_TICKS 20u
#define AUDIO_SAMPLE_RATE_HZ     (AUDIO_TIMER_FREQ_HZ / AUDIO_TIMER_PERIOD_TICKS)

/* Sine table: 2^10 = 1024 entries */
#define AUDIO_LUT_BITS 10u
#define AUDIO_LUT_SIZE (1u << AUDIO_LUT_BITS)

/* Limits enforced by the CLI */
#define AUDIO_FREQ_MIN_HZ    20u
#define AUDIO_FREQ_MAX_HZ    10000u
#define AUDIO_VOLUME_MAX_PCT 100u

/* Loudness of 'audio win', 'lose' and 'tie', 0 - 100 */
#define AUDIO_JINGLE_VOLUME_PCT 10u

/******************************************************************************/
/* Public API                                                                 */
/******************************************************************************/

typedef enum
{
    AUDIO_CMD_STOP = 0,
    AUDIO_CMD_PLAY = 1,
    AUDIO_CMD_WIN,
    AUDIO_CMD_LOSE,
    AUDIO_CMD_TIE,
    AUDIO_CMD_ALERT /* shake warning */
} audio_cmd_t;

typedef struct
{
    audio_cmd_t cmd;
    uint32_t freq_hz;     /* used by AUDIO_CMD_PLAY */
    uint32_t volume_pct;  /* 0 - 100, used by AUDIO_CMD_PLAY */
} audio_msg_t;

extern QueueHandle_t q_audio;

/* Call once from main() before vTaskStartScheduler() */
void task_audio_init(void);

/* Convenience wrappers that other tasks can call.  Return pdPASS if the
 * request was queued. */
BaseType_t audio_play(uint32_t volume_pct, uint32_t freq_hz);
BaseType_t audio_stop(void);
BaseType_t audio_play_jingle(audio_cmd_t jingle); /* AUDIO_CMD_WIN, _LOSE or _TIE */

#endif
