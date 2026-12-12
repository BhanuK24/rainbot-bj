/**
 * @file task_servo.c
 * @brief
 * Hobby servo driver (3 channels) with a CLI test command.
 *
 * Each channel uses one HAL PWM block: 20 ms period, pulse width in
 * microseconds.  The blackjack gestures run in their own task, fed by a queue;
 * the other CLI commands update the PWM directly.  A channel whose pin cannot do PWM is marked unavailable and the
 * program keeps running.
 *
 * CLI
 * ---
 *    servo <ch 1-3> <pulse_us>     e.g.  servo 1 1500
 *    servo <ch 1-3> center
 *    servo <ch 1-3> shake          min, max, min, center
 *    servo <ch 1-3> off            stop the signal on that channel
 *    servo center                  center all channels
 *    servo stand                   channel 1: 1000, 2000, 1000, center
 *    servo hit                     channel 2: 1200, center, 1200, center
 *    servo split                   channel 3: 2100 for 1.25 s, center
 *    servo double                  channel 2: 2100 for 1.25 s, center
 *    servo status
 *
 * NOTE: task_console_rx() passes the CLI output to task_print() as a printf
 * FORMAT string, so no percent characters are used in any CLI string here.
 */
#include "task_servo.h"
#include <string.h>

/******************************************************************************/
/* Private data                                                               */
/******************************************************************************/
static cyhal_pwm_t servo_pwm[SERVO_NUM_CHANNELS];
static bool servo_ready[SERVO_NUM_CHANNELS];     /* PWM block was set up */
static bool servo_running[SERVO_NUM_CHANNELS];   /* signal currently on  */
static uint32_t servo_pulse_us[SERVO_NUM_CHANNELS];

static const cyhal_gpio_t servo_pins[SERVO_NUM_CHANNELS] =
    {SERVO_PIN_1, SERVO_PIN_2, SERVO_PIN_3};

static BaseType_t cli_handler_servo(
    char *pcWriteBuffer,
    size_t xWriteBufferLen,
    const char *pcCommandString);

static const CLI_Command_Definition_t xServo =
    {
        "servo",
        "\r\nservo <ch 1-3> <pulse_us> | center | shake | off\r\n"
        "   Drive a servo.  500-2500 us is the MG90S range; 1500 is center.\r\n"
        "   Example: servo 1 1500\r\n"
        "servo center\r\n"
        "   Center all channels.\r\n"
        "servo stand\r\n"
        "   Channel 1 only: 1000, 2000, 1000 us, then center.\r\n"
        "servo hit\r\n"
        "   Channel 2 only: 1200 us, center, 1200 us, center.\r\n"
        "servo split\r\n"
        "   Channel 3 only: 2100 us for 1.25 s, then center.\r\n"
        "servo double\r\n"
        "   Channel 2 only: 2100 us for 1.25 s, then center.\r\n"
        "servo status\r\n"
        "   Show each channel's pin, state and pulse width.\r\n",
        cli_handler_servo,
        -1 /* 1 or 2 parameters, validated in the handler */
};

/******************************************************************************/
/* Public functions                                                           */
/******************************************************************************/
bool servo_set_pulse_us(uint32_t channel, uint32_t pulse_us)
{
    uint32_t i = channel - 1u;

    if ((channel < 1u) || (channel > SERVO_NUM_CHANNELS) || !servo_ready[i])
    {
        return false;
    }

    if (pulse_us < SERVO_PULSE_MIN_US)
    {
        pulse_us = SERVO_PULSE_MIN_US;
    }
    if (pulse_us > SERVO_PULSE_MAX_US)
    {
        pulse_us = SERVO_PULSE_MAX_US;
    }

    if (cyhal_pwm_set_period(&servo_pwm[i], SERVO_PERIOD_US, pulse_us) != CY_RSLT_SUCCESS)
    {
        return false;
    }

    if (!servo_running[i])
    {
        if (cyhal_pwm_start(&servo_pwm[i]) != CY_RSLT_SUCCESS)
        {
            return false;
        }
        servo_running[i] = true;
    }

    servo_pulse_us[i] = pulse_us;
    return true;
}

bool servo_off(uint32_t channel)
{
    uint32_t i = channel - 1u;

    if ((channel < 1u) || (channel > SERVO_NUM_CHANNELS) || !servo_ready[i])
    {
        return false;
    }

    cyhal_pwm_stop(&servo_pwm[i]);
    servo_running[i] = false;
    return true;
}

/******************************************************************************/
/* Movement and gestures                                                      */
/******************************************************************************/
static QueueHandle_t q_servo_gesture;

/* Move to target_us in steps of step_us per PWM period; step_us 0 jumps.  A
 * channel that was never driven has no known position, so it jumps too. */
static void servo_move(uint32_t ch, uint32_t target_us, uint32_t step_us)
{
    uint32_t pos = servo_pulse_us[ch - 1u];

    while ((step_us != 0u) && (pos != 0u) && servo_ready[ch - 1u] &&
           ((pos + step_us < target_us) || (target_us + step_us < pos)))
    {
        pos = (pos < target_us) ? (pos + step_us) : (pos - step_us);
        servo_set_pulse_us(ch, pos);
        vTaskDelay(pdMS_TO_TICKS(SERVO_PERIOD_US / 1000u));
    }
    servo_set_pulse_us(ch, target_us);
}

/* lo, hi, lo, center.
 * ponytail: blocks the console for the whole move; move to a task if other
 * commands must run during it */
static void servo_shake(uint32_t ch, uint32_t lo_us, uint32_t hi_us, uint32_t step_us)
{
    const uint32_t steps[] = {lo_us, hi_us, lo_us};
    uint32_t i;

    for (i = 0; i < sizeof(steps) / sizeof(steps[0]); i++)
    {
        servo_move(ch, steps[i], step_us);
        vTaskDelay(pdMS_TO_TICKS(SERVO_SHAKE_MS));
    }
    servo_move(ch, SERVO_PULSE_CENTER_US, step_us);
}

bool servo_gesture(servo_gesture_t gesture)
{
    return (q_servo_gesture != NULL) &&
           (xQueueSendToBack(q_servo_gesture, &gesture, 0) == pdPASS);
}

static volatile bool s_gesturing = false;
static volatile TickType_t s_gesture_end = 0;

bool servo_moving(void)
{
    return s_gesturing ||
           (q_servo_gesture != NULL && uxQueueMessagesWaiting(q_servo_gesture) > 0) ||
           (xTaskGetTickCount() - s_gesture_end) < pdMS_TO_TICKS(500u);
}

static void task_servo_gesture(void *param)
{
    servo_gesture_t gesture;

    (void)param;
    for (;;)
    {
        xQueueReceive(q_servo_gesture, &gesture, portMAX_DELAY);
        s_gesturing = true;

        switch (gesture)
        {
        case SERVO_GESTURE_HIT:
            servo_shake(2u, 1200u, SERVO_PULSE_CENTER_US, SERVO_HIT_STEP_US); /* ends at center */
            break;

        case SERVO_GESTURE_STAND:
            servo_shake(1u, 1000u, 2000u, SERVO_STAND_STEP_US);
            break;

        case SERVO_GESTURE_DOUBLE:
            servo_move(2u, 2100u, SERVO_DOUBLE_STEP_US);
            vTaskDelay(pdMS_TO_TICKS(1250u));
            servo_move(2u, SERVO_PULSE_CENTER_US, SERVO_DOUBLE_STEP_US);
            break;

        case SERVO_GESTURE_SPLIT:
            servo_move(3u, 2100u, SERVO_SPLIT_STEP_US);
            vTaskDelay(pdMS_TO_TICKS(1250u));
            servo_move(3u, SERVO_PULSE_CENTER_US, SERVO_SPLIT_STEP_US);
            break;

        default:
            break;
        }
        s_gesture_end = xTaskGetTickCount();
        s_gesturing = false;
    }
}

/******************************************************************************/
/* CLI handler                                                                */
/******************************************************************************/

/* Parse an unsigned decimal number from a (not NUL terminated) parameter */
static bool servo_parse_uint(const char *s, BaseType_t len, uint32_t *out)
{
    uint32_t value = 0;
    BaseType_t i;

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

static bool servo_word_is(const char *s, BaseType_t len, const char *word)
{
    return (s != NULL) && (len == (BaseType_t)strlen(word)) &&
           (strncmp(s, word, (size_t)len) == 0);
}

static BaseType_t cli_handler_servo(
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
    uint32_t ch = 0;
    uint32_t us = 0;
    uint32_t i;
    size_t used;

    configASSERT(pcWriteBuffer);
    memset(pcWriteBuffer, 0x00, xWriteBufferLen);

    p1 = FreeRTOS_CLIGetParameter(pcCommandString, 1, &len1);
    p2 = FreeRTOS_CLIGetParameter(pcCommandString, 2, &len2);
    p3 = FreeRTOS_CLIGetParameter(pcCommandString, 3, &len3);

    if ((p1 != NULL) && (p2 == NULL) && servo_word_is(p1, len1, "status"))
    {
        used = (size_t)snprintf(pcWriteBuffer, xWriteBufferLen, "\r\n");
        for (i = 0; (i < SERVO_NUM_CHANNELS) && (used < xWriteBufferLen); i++)
        {
            if (!servo_ready[i])
            {
                used += (size_t)snprintf(pcWriteBuffer + used, xWriteBufferLen - used,
                                         "ch %u: PWM setup FAILED on this pin\r\n",
                                         (unsigned)(i + 1u));
            }
            else if (servo_running[i])
            {
                used += (size_t)snprintf(pcWriteBuffer + used, xWriteBufferLen - used,
                                         "ch %u: on, %u us\r\n",
                                         (unsigned)(i + 1u), (unsigned)servo_pulse_us[i]);
            }
            else
            {
                used += (size_t)snprintf(pcWriteBuffer + used, xWriteBufferLen - used,
                                         "ch %u: off\r\n", (unsigned)(i + 1u));
            }
        }
    }
    else if ((p1 != NULL) && (p2 == NULL) && servo_word_is(p1, len1, "center"))
    {
        bool ok = true;

        for (i = 1u; i <= SERVO_NUM_CHANNELS; i++)
        {
            ok = servo_set_pulse_us(i, SERVO_PULSE_CENTER_US) && ok;
        }
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 ok ? "\r\nAll channels centered\r\n"
                    : "\r\nSome channels failed, see servo status\r\n");
    }
    else if ((p1 != NULL) && (p2 == NULL) && servo_word_is(p1, len1, "stand"))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 servo_gesture(SERVO_GESTURE_STAND) ? "\r\nStand queued\r\n"
                                                  : "\r\nServo busy\r\n");
    }
    else if ((p1 != NULL) && (p2 == NULL) && servo_word_is(p1, len1, "hit"))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 servo_gesture(SERVO_GESTURE_HIT) ? "\r\nHit queued\r\n"
                                                  : "\r\nServo busy\r\n");
    }
    else if ((p1 != NULL) && (p2 == NULL) && servo_word_is(p1, len1, "split"))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 servo_gesture(SERVO_GESTURE_SPLIT) ? "\r\nSplit queued\r\n"
                                                  : "\r\nServo busy\r\n");
    }
    else if ((p1 != NULL) && (p2 == NULL) && servo_word_is(p1, len1, "double"))
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 servo_gesture(SERVO_GESTURE_DOUBLE) ? "\r\nDouble queued\r\n"
                                                  : "\r\nServo busy\r\n");
    }
    else if ((p1 != NULL) && (p2 != NULL) && (p3 == NULL) &&
             servo_parse_uint(p1, len1, &ch) &&
             (ch >= 1u) && (ch <= SERVO_NUM_CHANNELS))
    {
        if (!servo_ready[ch - 1u])
        {
            snprintf(pcWriteBuffer, xWriteBufferLen,
                     "\r\nChannel %u PWM is not available (pin cannot do PWM)\r\n",
                     (unsigned)ch);
        }
        else if (servo_word_is(p2, len2, "off"))
        {
            servo_off(ch);
            snprintf(pcWriteBuffer, xWriteBufferLen, "\r\nChannel %u off\r\n", (unsigned)ch);
        }
        else if (servo_word_is(p2, len2, "center"))
        {
            servo_set_pulse_us(ch, SERVO_PULSE_CENTER_US);
            snprintf(pcWriteBuffer, xWriteBufferLen,
                     "\r\nChannel %u: %u us (center)\r\n",
                     (unsigned)ch, (unsigned)SERVO_PULSE_CENTER_US);
        }
        else if (servo_word_is(p2, len2, "shake"))
        {
            servo_shake(ch, SERVO_PULSE_MIN_US, SERVO_PULSE_MAX_US, 0u);
            snprintf(pcWriteBuffer, xWriteBufferLen,
                     "\r\nChannel %u shake done\r\n", (unsigned)ch);
        }
        else if (servo_parse_uint(p2, len2, &us))
        {
            if ((us < SERVO_PULSE_MIN_US) || (us > SERVO_PULSE_MAX_US))
            {
                snprintf(pcWriteBuffer, xWriteBufferLen,
                         "\r\nPulse must be %u - %u us\r\n",
                         (unsigned)SERVO_PULSE_MIN_US, (unsigned)SERVO_PULSE_MAX_US);
            }
            else if (servo_set_pulse_us(ch, us))
            {
                snprintf(pcWriteBuffer, xWriteBufferLen,
                         "\r\nChannel %u: %u us\r\n", (unsigned)ch, (unsigned)us);
            }
            else
            {
                snprintf(pcWriteBuffer, xWriteBufferLen, "\r\nPWM update failed\r\n");
            }
        }
        else
        {
            snprintf(pcWriteBuffer, xWriteBufferLen,
                     "\r\nUsage: servo <ch 1-3> <pulse_us> | center | shake | off\r\n");
        }
    }
    else
    {
        snprintf(pcWriteBuffer, xWriteBufferLen,
                 "\r\nUsage: servo <ch 1-3> <pulse_us> | center | shake | off | servo center | servo stand | servo hit | servo split | servo double | servo status\r\n");
    }

    /* Indicate that the command has completed */
    return pdFALSE;
}

/******************************************************************************/
/* Initialization                                                             */
/******************************************************************************/
void task_servo_init(void)
{
    uint32_t i;

    for (i = 0; i < SERVO_NUM_CHANNELS; i++)
    {
        servo_ready[i] = false;
        servo_running[i] = false;
        servo_pulse_us[i] = 0;

        /* Fails if the pin cannot be routed to a PWM block; that channel is
         * then reported as unavailable instead of stopping the program. */
        if (cyhal_pwm_init(&servo_pwm[i], servo_pins[i], NULL) == CY_RSLT_SUCCESS)
        {
            servo_ready[i] = true;
        }
    }

    /* Center every channel at boot */
    for (i = 1u; i <= SERVO_NUM_CHANNELS; i++)
    {
        servo_set_pulse_us(i, SERVO_PULSE_CENTER_US);
    }

    q_servo_gesture = xQueueCreate(8, sizeof(servo_gesture_t));
    CY_ASSERT(q_servo_gesture != NULL);
    xTaskCreate(task_servo_gesture, "Task Servo", 2 * configMINIMAL_STACK_SIZE,
                NULL, tskIDLE_PRIORITY + 2, NULL);

    FreeRTOS_CLIRegisterCommand(&xServo);
}
