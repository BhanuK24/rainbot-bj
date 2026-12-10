/**
 * @file task_audio.c
 * @brief
 * Audio amplifier driver.
 *
 * How it works
 * ------------
 *  - A sine lookup table (AUDIO_LUT_SIZE signed 16-bit values) is built once
 *    at start-up.
 *  - A hardware timer interrupt fires at AUDIO_SAMPLE_RATE_HZ.  Each time it
 *    fires, the ISR reads one table entry, scales it by the volume, centers it
 *    on mid-scale and writes it to the DAC.
 *  - The pitch is set by how far the table index advances per sample.  A 32-bit
 *    phase accumulator is used so any frequency can be produced, not just
 *    multiples of (sample rate / table size):
 *
 *        phase_step = freq * 2^32 / sample_rate
 *        index      = phase >> (32 - AUDIO_LUT_BITS)
 *
 *  - The volume is a gain of 0..256 (256 == 100%), so the ISR only needs a
 *    multiply and a divide by 256.
 *  - A FreeRTOS "gatekeeper" task owns the hardware.  Other tasks (the CLI
 *    included) send audio_msg_t requests to q_audio.
 *  - The task fades the volume in and out so starting/stopping the tone does
 *    not produce a loud click in the speaker.
 *
 * CLI
 * ---
 *    audio <volume 0-100> <freq Hz>     e.g.  audio 25 1000
 *    audio win | audio lose             short tune, 1.4 s / 2.1 s
 *    audio off
 *
 * NOTE: task_console_rx() passes the CLI output string to task_print(), which
 * treats it as a printf FORMAT string.  A '%' character in any CLI output or
 * help text would therefore be interpreted as a format specifier, so none are
 * used in this file's CLI strings.
 */
#include "task_audio.h"
#include <math.h>

/******************************************************************************/
/* Private macros                                                             */
/******************************************************************************/

/* DAC is written with a 16-bit value, 0x0000 - 0xFFFF.  The sine is centered
 * on mid-scale; the amplifier input is AC coupled so the DC offset is removed */
#define AUDIO_DAC_MIDSCALE 0x8000

/* Volume is stored as a gain where 256 == 100% */
#define AUDIO_GAIN_ONE 256u

/* Fade step (in gain counts) taken once per RTOS tick while ramping */
#define AUDIO_RAMP_STEP 8u

/* The timer ISR does not call any FreeRTOS API, so it may use a priority that
 * is numerically lower (i.e. more urgent) than the FreeRTOS syscall limit.
 * That keeps the sample timing clean when FreeRTOS enters critical sections. */
#define AUDIO_TIMER_ISR_PRIORITY 2u

/* How long a caller will wait to put a request in the queue */
#define AUDIO_QUEUE_TIMEOUT_MS 100u

/******************************************************************************/
/* Function declarations                                                      */
/******************************************************************************/
static void task_audio(void *param);
static void audio_timer_isr(void *callback_arg, cyhal_timer_event_t event);

static BaseType_t cli_handler_audio(
    char *pcWriteBuffer,
    size_t xWriteBufferLen,
    const char *pcCommandString);

/******************************************************************************/
/* Global variables                                                           */
/******************************************************************************/
QueueHandle_t q_audio;

/* The HAL objects must stay valid for as long as they are in use, so they live
 * at file scope rather than on a task stack */
static cyhal_dac_t dac_obj;
static cyhal_timer_t audio_timer;

/* Sine lookup table: one full cycle, amplitude +/-32767 */
static int16_t sine_lut[AUDIO_LUT_SIZE];

/* State shared between the task (writer) and the timer ISR (reader).
 * 32-bit aligned loads/stores are atomic on the Cortex-M4. */
static volatile uint32_t s_phase = 0;      /* current position in the cycle */
static volatile uint32_t s_phase_step = 0; /* how far to advance per sample */
static volatile uint32_t s_gain = 0;       /* 0 .. AUDIO_GAIN_ONE */

/* The CLI command definition for the audio command */
static const CLI_Command_Definition_t xAudio =
    {
        "audio",
        "\r\naudio <vol 0-100> <freq Hz> | audio win | audio lose | audio tie | audio off\r\n"
        "   Play a sine wave on the amplifier.  Example: audio 25 1000\r\n",
        cli_handler_audio,
        -1 /* 1 or 2 parameters, validated in the handler */
};

/******************************************************************************/
/* Helpers                                                                    */
/******************************************************************************/

/* Fill the lookup table with one cycle of a sine wave */
static void audio_build_sine_lut(void)
{
    uint32_t i;

    for (i = 0; i < AUDIO_LUT_SIZE; i++)
    {
        float angle = (2.0f * 3.14159265f * (float)i) / (float)AUDIO_LUT_SIZE;
        sine_lut[i] = (int16_t)lroundf(32767.0f * sinf(angle));
    }
}

/* Phase accumulator increment needed to produce freq_hz */
static uint32_t audio_freq_to_step(uint32_t freq_hz)
{
    if (freq_hz < AUDIO_FREQ_MIN_HZ)
    {
        freq_hz = AUDIO_FREQ_MIN_HZ;
    }
    if (freq_hz > AUDIO_FREQ_MAX_HZ)
    {
        freq_hz = AUDIO_FREQ_MAX_HZ;
    }
    return (uint32_t)((((uint64_t)freq_hz) << 32) / AUDIO_SAMPLE_RATE_HZ);
}

/* Convert a 0..100 volume to a 0..AUDIO_GAIN_ONE gain */
static uint32_t audio_pct_to_gain(uint32_t volume_pct)
{
    if (volume_pct > AUDIO_VOLUME_MAX_PCT)
    {
        volume_pct = AUDIO_VOLUME_MAX_PCT;
    }
    return (volume_pct * AUDIO_GAIN_ONE) / AUDIO_VOLUME_MAX_PCT;
}

/* Move s_gain to target one small step per RTOS tick (fade in / fade out) */
static void audio_ramp_gain(uint32_t target)
{
    uint32_t g = s_gain;

    while (g != target)
    {
        if (g < target)
        {
            g = ((target - g) > AUDIO_RAMP_STEP) ? (g + AUDIO_RAMP_STEP) : target;
        }
        else
        {
            g = ((g - target) > AUDIO_RAMP_STEP) ? (g - AUDIO_RAMP_STEP) : target;
        }
        s_gain = g;
        vTaskDelay(1);
    }
}

/******************************************************************************/
/* Timer ISR: writes one DAC sample                                           */
/******************************************************************************/
static void audio_timer_isr(void *callback_arg, cyhal_timer_event_t event)
{
    uint32_t index;
    int32_t sample;

    (void)callback_arg;
    (void)event;

    /* Look up the sine value for the current phase */
    index = s_phase >> (32u - AUDIO_LUT_BITS);

    /* Scale by the volume (gain of 256 leaves the value unchanged) */
    sample = ((int32_t)sine_lut[index] * (int32_t)s_gain) / (int32_t)AUDIO_GAIN_ONE;

    /* Center on mid-scale and output */
    cyhal_dac_write(&dac_obj, (uint16_t)(AUDIO_DAC_MIDSCALE + sample));

    /* Advance to the next sample (wraps naturally at 2^32) */
    s_phase += s_phase_step;
}

typedef struct
{
    uint16_t hz;
    uint16_t ms;
} audio_note_t;

/* Rising C E G C' G C' */
static const audio_note_t jingle_win[] =
    {{523, 150}, {659, 150}, {784, 150}, {1047, 300}, {784, 150}, {1047, 450}};

/* Sad trombone: wah, wah, wah, then a long wobbling waaah.  0 Hz is a rest. */
/* two flat "meh" beeps on the same note: neither up nor down */
static const audio_note_t jingle_tie[] =
    {{659, 180}, {0, 100}, {659, 400}};

static const audio_note_t jingle_alert[] =
    {{988, 120}, {0, 60}, {988, 120}, {0, 60}, {988, 120}};

static const audio_note_t jingle_lose[] =
    {{587, 300}, {0, 80}, {554, 300}, {0, 80}, {523, 300}, {0, 80},
     {494, 120}, {466, 120}, {494, 120}, {466, 120},
     {494, 120}, {466, 120}, {494, 120}, {466, 120}};

/* The three helpers below run only inside task_audio, which owns the hardware */
static bool s_running = false;

static void audio_tone(uint32_t volume_pct, uint32_t freq_hz)
{
    /* Pitch changes take effect immediately.  The phase is not reset, so the
     * waveform stays continuous (no click). */
    s_phase_step = audio_freq_to_step(freq_hz);

    if (!s_running)
    {
        /* Start from silence and fade up to the requested volume */
        s_gain = 0;
        s_phase = 0;
        cyhal_timer_start(&audio_timer);
        s_running = true;
    }

    audio_ramp_gain(audio_pct_to_gain(volume_pct));
}

static void audio_silence(void)
{
    if (s_running)
    {
        audio_ramp_gain(0);
        cyhal_timer_stop(&audio_timer);

        /* Park the DAC at mid-scale (zero signal) */
        cyhal_dac_write(&dac_obj, AUDIO_DAC_MIDSCALE);
        s_running = false;
    }
}

static void audio_jingle(const audio_note_t *notes, uint32_t count)
{
    uint32_t i;

    for (i = 0; i < count; i++)
    {
        if (notes[i].hz == 0u)
        {
            audio_silence();
        }
        else
        {
            audio_tone(AUDIO_JINGLE_VOLUME_PCT, notes[i].hz);
        }
        vTaskDelay(pdMS_TO_TICKS(notes[i].ms));
    }
    audio_silence();
}

/******************************************************************************/
/* Gatekeeper task                                                            */
/******************************************************************************/
static void task_audio(void *param)
{
    audio_msg_t msg;

    (void)param;

#ifdef AUDIO_PIN_STANDBY_N
    /* Take the amplifier out of standby and let its load diagnostics finish */
    cyhal_gpio_write(AUDIO_PIN_STANDBY_N, 1);
    vTaskDelay(pdMS_TO_TICKS(AUDIO_AMP_STARTUP_MS));
#endif

    for (;;)
    {
        xQueueReceive(q_audio, &msg, portMAX_DELAY);

        switch (msg.cmd)
        {
        case AUDIO_CMD_PLAY:
            audio_tone(msg.volume_pct, msg.freq_hz);
            break;

        case AUDIO_CMD_STOP:
            audio_silence();
            break;

        case AUDIO_CMD_WIN:
            audio_jingle(jingle_win, sizeof(jingle_win) / sizeof(jingle_win[0]));
            break;

        case AUDIO_CMD_TIE:
            audio_jingle(jingle_tie, sizeof(jingle_tie) / sizeof(jingle_tie[0]));
            break;

        case AUDIO_CMD_ALERT:
            audio_jingle(jingle_alert, sizeof(jingle_alert) / sizeof(jingle_alert[0]));
            break;

        case AUDIO_CMD_LOSE:
            audio_jingle(jingle_lose, sizeof(jingle_lose) / sizeof(jingle_lose[0]));
            break;

        default:
            break;
        }
    }
}

/******************************************************************************/
/* CLI handler                                                                */
/******************************************************************************/

/* Parse an unsigned decimal number from a (not NUL terminated) parameter */
static bool audio_parse_uint(const char *s, BaseType_t len, uint32_t *out)
{
    uint32_t value = 0;
    BaseType_t i;

    /* Limit to 9 digits so the value cannot overflow 32 bits */
    if ((s == NULL) || (len <= 0) || (len > 9))
    {
        return false;
    }

    for (i = 0; i < len; i++)
    {
        if ((s[i] < '0') || (s[i] > '9'))
        {
            return false;
        }
        value = (value * 10u) + (uint32_t)(s[i] - '0');
    }

    *out = value;
    return true;
}

/* FreeRTOS CLI Handler for the 'audio' command */
static BaseType_t cli_handler_audio(
    char *pcWriteBuffer,
    size_t xWriteBufferLen,
    const char *pcCommandString)
{
    const char *p1;
    const char *p2;
    const char *p3;
    BaseType_t len1 = 0;
    BaseType_t len2 = 0;
    BaseType_t len3 = 0;
    uint32_t volume = 0;
    uint32_t freq = 0;

    configASSERT(pcWriteBuffer);
    memset(pcWriteBuffer, 0x00, xWriteBufferLen);

    p1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len1);
    p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len2);
    p3 = FreeRTOS_CLIGetParameter(pcCommandString, 3, &len3);

    if ((p1 != NULL) && (p2 == NULL) && (len1 == 3) && (strncmp(p1, "off", 3) == 0))
    {
        /* audio off */
        if (audio_stop() == pdPASS)
        {
            snprintf(pcWriteBuffer, xWriteBufferLen, "\r\nAudio off\r\n");
        }
        else
        {
            snprintf(pcWriteBuffer, xWriteBufferLen, "\r\nAudio task busy\r\n");
        }
    }
    else if ((p1 != NULL) && (p2 == NULL) && (len1 == 3) && (strncmp(p1, "win", 3) == 0))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 (audio_play_jingle(AUDIO_CMD_WIN) == pdPASS) ? "\r\nWin jingle\r\n"
                     : "\r\nAudio task busy\r\n");
    }
    else if ((p1 != NULL) && (p2 == NULL) && (len1 == 3) && (strncmp(p1, "tie", 3) == 0))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen, "%s",
                 (audio_play_jingle(AUDIO_CMD_TIE) == pdPASS) ? "\r\nTie jingle\r\n"
                                                              : "\r\nAudio busy\r\n");
    }
    else if ((p1 != NULL) && (p2 == NULL) && (len1 == 4) && (strncmp(p1, "lose", 4) == 0))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 (audio_play_jingle(AUDIO_CMD_LOSE) == pdPASS) ? "\r\nLose jingle\r\n"
                     : "\r\nAudio task busy\r\n");
    }
    else if ((p1 != NULL) && (p2 != NULL) && (p3 == NULL) &&
             audio_parse_uint(p1, len1, &volume) &&
             audio_parse_uint(p2, len2, &freq))
    {
        /* audio <volume> <freq> */
        if (volume > AUDIO_VOLUME_MAX_PCT)
        {
            snprintf(pcWriteBuffer, xWriteBufferLen,
                     "\r\nVolume must be 0 - %u\r\n", (unsigned)AUDIO_VOLUME_MAX_PCT);
        }
        else if ((freq < AUDIO_FREQ_MIN_HZ) || (freq > AUDIO_FREQ_MAX_HZ))
        {
            snprintf(pcWriteBuffer, xWriteBufferLen,
                     "\r\nFrequency must be %u - %u Hz\r\n",
                     (unsigned)AUDIO_FREQ_MIN_HZ, (unsigned)AUDIO_FREQ_MAX_HZ);
        }
        else if (audio_play(volume, freq) == pdPASS)
        {
            snprintf(pcWriteBuffer, xWriteBufferLen,
                     "\r\nPlaying sine: volume %u of 100, %u Hz\r\n",
                     (unsigned)volume, (unsigned)freq);
        }
        else
        {
            snprintf(pcWriteBuffer, xWriteBufferLen, "\r\nAudio task busy\r\n");
        }
    }
    else
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nUsage: audio <vol 0-100> <freq Hz> | audio win | audio lose | audio tie | audio off\r\n");
    }

    /* Indicate that the command has completed */
    return pdFALSE;
}

/******************************************************************************/
/* Public functions                                                           */
/******************************************************************************/
BaseType_t audio_play(uint32_t volume_pct, uint32_t freq_hz)
{
    audio_msg_t msg;

    msg.cmd = AUDIO_CMD_PLAY;
    msg.freq_hz = freq_hz;
    msg.volume_pct = volume_pct;

    return xQueueSendToBack(q_audio, &msg, pdMS_TO_TICKS(AUDIO_QUEUE_TIMEOUT_MS));
}

BaseType_t audio_stop(void)
{
    audio_msg_t msg;

    msg.cmd = AUDIO_CMD_STOP;
    msg.freq_hz = 0;
    msg.volume_pct = 0;

    return xQueueSendToBack(q_audio, &msg, pdMS_TO_TICKS(AUDIO_QUEUE_TIMEOUT_MS));
}

BaseType_t audio_play_jingle(audio_cmd_t jingle)
{
    audio_msg_t msg = {.cmd = jingle};

    return xQueueSendToBack(q_audio, &msg, pdMS_TO_TICKS(AUDIO_QUEUE_TIMEOUT_MS));
}

void task_audio_init(void)
{
    cy_rslt_t rslt;

    /* Amplifier control pins (only if wired to GPIOs).  Start muted-off and in
     * standby; the task releases STANDBY once the scheduler is running. */
#ifdef AUDIO_PIN_MUTE
    rslt = cyhal_gpio_configure(AUDIO_PIN_MUTE, CYHAL_GPIO_DIR_OUTPUT, CYHAL_GPIO_DRIVE_STRONG);
    CY_ASSERT(CY_RSLT_SUCCESS == rslt);
    cyhal_gpio_write(AUDIO_PIN_MUTE, 0); /* MUTE is active high: 0 == not muted */
#endif
#ifdef AUDIO_PIN_STANDBY_N
    rslt = cyhal_gpio_configure(AUDIO_PIN_STANDBY_N, CYHAL_GPIO_DIR_OUTPUT, CYHAL_GPIO_DRIVE_STRONG);
    CY_ASSERT(CY_RSLT_SUCCESS == rslt);
    cyhal_gpio_write(AUDIO_PIN_STANDBY_N, 0); /* STANDBY is active low: 0 == standby */
#endif

    /* Build the sine table */
    audio_build_sine_lut();

    /* Initialize the DAC on P9_6 and park it at mid-scale (silence) */
    rslt = cyhal_dac_init(&dac_obj, AUDIO_DAC_PIN);
    CY_ASSERT(CY_RSLT_SUCCESS == rslt);
    cyhal_dac_write(&dac_obj, AUDIO_DAC_MIDSCALE);

    /* Timer that sets the sample rate.  It is configured here but only started
     * when a tone is requested. */
    const cyhal_timer_cfg_t timer_cfg =
        {
            .compare_value = 0,
            .period = AUDIO_TIMER_PERIOD_TICKS - 1u, /* counts 0..period */
            .direction = CYHAL_TIMER_DIR_UP,
            .is_compare = false,
            .is_continuous = true,
            .value = 0};

    rslt = cyhal_timer_init(&audio_timer, NC, NULL);
    CY_ASSERT(CY_RSLT_SUCCESS == rslt);

    rslt = cyhal_timer_configure(&audio_timer, &timer_cfg);
    CY_ASSERT(CY_RSLT_SUCCESS == rslt);

    rslt = cyhal_timer_set_frequency(&audio_timer, AUDIO_TIMER_FREQ_HZ);
    CY_ASSERT(CY_RSLT_SUCCESS == rslt);

    cyhal_timer_register_callback(&audio_timer, audio_timer_isr, NULL);
    cyhal_timer_enable_event(
        &audio_timer,
        CYHAL_TIMER_IRQ_TERMINAL_COUNT,
        AUDIO_TIMER_ISR_PRIORITY,
        true);

    (void)rslt; /* avoids an unused warning when CY_ASSERT is compiled out */

    /* Queue used to send requests to the audio task */
    q_audio = xQueueCreate(4, sizeof(audio_msg_t));

    /* Register the CLI command */
    FreeRTOS_CLIRegisterCommand(&xAudio);

    /* Create the task that owns the audio hardware */
    xTaskCreate(
        task_audio,
        "Task_Audio",
        configMINIMAL_STACK_SIZE,
        NULL,
        configMAX_PRIORITIES - 6,
        NULL);
}
