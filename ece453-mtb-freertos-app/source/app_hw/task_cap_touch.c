/** CAP1114-1 touch monitoring, controlled through a queue like task_blink.
 * Register definitions: Microchip DS00002444A, sections 4.1.2 and 6.
 * https://ww1.microchip.com/downloads/en/DeviceDoc/00002444A.pdf
 */
#include "task_cap_touch.h"
#include "i2c.h"
#include "task_console.h"
#include "task_blackjack.h"
#include <string.h>

#define CAP_TOUCH_RESET_CS          11u   /* touching this pad = cancel round + new shoe */
#define CAP_TOUCH_NEW_CS            7u    /* touching this pad = bj new */

#define CAP1114_ADDRESS             0x28u /* 7-bit address, CAP1114-1 */
#define CAP1114_MAIN_CONTROL        0x00u
#define CAP1114_BUTTON_STATUS_1     0x03u
#define CAP1114_BUTTON_STATUS_2     0x04u
#define CAP1114_CS1_DELTA_COUNT     0x10u
#define CAP1114_CONFIGURATION       0x20u
#define CAP1114_SENSOR_ENABLE       0x21u
#define CAP1114_CONFIGURATION_2     0x40u
#define CAP1114_GROUP_ENABLE        0x41u
#define CAP1114_PRODUCT_ID          0xFDu
#define CAP1114_MANUFACTURER_ID     0xFEu
#define CAP1114_POLL_MS             50u
/* A pad must read the same this many polls in a row to change state, so about
 * 200-250 ms. Raise it if noise still triggers, lower it if taps are missed. */
#define CAP1114_DEBOUNCE_SAMPLES    5u
#define CAP1114_RETRY_MS            1000u
#define CAP1114_I2C_TIMEOUT_MS      20u

QueueHandle_t q_cap_touch;

/* All register helpers are called with Semaphore_I2C held. Memory reads
 * perform the register-pointer write and repeated-start read as one operation.
 */
static cy_rslt_t read_register(uint8_t reg, uint8_t *value)
{
    return cyhal_i2c_master_mem_read(&i2c_master_obj, CAP1114_ADDRESS,
        reg, 1, value, 1, CAP1114_I2C_TIMEOUT_MS);
}

static cy_rslt_t write_register(uint8_t reg, uint8_t value)
{
    return cyhal_i2c_master_mem_write(&i2c_master_obj, CAP1114_ADDRESS,
        reg, 1, &value, 1, CAP1114_I2C_TIMEOUT_MS);
}

static bool configure_sensor(void)
{
    uint8_t product = 0, manufacturer = 0;
    bool success;

    if (xSemaphoreTake(Semaphore_I2C,
                       pdMS_TO_TICKS(CAP1114_I2C_TIMEOUT_MS)) != pdTRUE)
        return false;

    success = read_register(CAP1114_PRODUCT_ID, &product) == CY_RSLT_SUCCESS &&
        read_register(CAP1114_MANUFACTURER_ID, &manufacturer) == CY_RSLT_SUCCESS &&
        product == 0x3Au && manufacturer == 0x5Du;

    if (success)
    {
        /* Pause scanning during setup. Use individual inputs for CS8-CS14,
         * disable repeat and maximum-duration recalibration so held touches
         * do not become new presses. Keep default sensitivity/thresholds.
         */
        success = write_register(CAP1114_MAIN_CONTROL, 0x40u) == CY_RSLT_SUCCESS &&
            write_register(CAP1114_CONFIGURATION, 0x20u) == CY_RSLT_SUCCESS &&
            write_register(CAP1114_CONFIGURATION_2, 0x02u) == CY_RSLT_SUCCESS &&
            write_register(CAP1114_SENSOR_ENABLE, 0xFFu) == CY_RSLT_SUCCESS &&
            write_register(CAP1114_GROUP_ENABLE, 0x7Fu) == CY_RSLT_SUCCESS &&
            write_register(CAP1114_MAIN_CONTROL, 0x00u) == CY_RSLT_SUCCESS;
    }
    xSemaphoreGive(Semaphore_I2C);
    return success;
}

static bool read_touches(uint16_t *touches, uint16_t count_channels, int delta_counts[14])
{
    uint8_t first = 0, second = 0, control = 0;
    bool success;

    if (xSemaphoreTake(Semaphore_I2C,
                       pdMS_TO_TICKS(CAP1114_I2C_TIMEOUT_MS)) != pdTRUE)
        return false;

    success = read_register(CAP1114_MAIN_CONTROL, &control) == CY_RSLT_SUCCESS &&
        read_register(CAP1114_BUTTON_STATUS_1, &first) == CY_RSLT_SUCCESS &&
        read_register(CAP1114_BUTTON_STATUS_2, &second) == CY_RSLT_SUCCESS;

    /* Only read delta registers whose output has been enabled. */
    for (unsigned channel = 0; success && channel < 14; ++channel)
    {
        if (count_channels & (1u << channel))
        {
            uint8_t delta = 0;
            success = read_register(CAP1114_CS1_DELTA_COUNT + channel, &delta) == CY_RSLT_SUCCESS;
            /* Delta count is an 8-bit two's-complement value (DS00002444A 6.11). */
            if (success)
                delta_counts[channel] = (delta < 0x80u) ? (int)delta : (int)delta - 256;
        }
    }
    /* Acknowledge INT even without an ALERT wire: released status bits
     * otherwise remain latched. Preserve the other main-control bits.
     */
    if (success)
        success = write_register(CAP1114_MAIN_CONTROL, control & 0xFEu) == CY_RSLT_SUCCESS;
    xSemaphoreGive(Semaphore_I2C);

    if (success)
    {
        /* Status 1 has CS1-CS6 in bits 0-5 (bits 6-7 are DOWN/UP).
         * Status 2 has CS7-CS14 in bits 0-7.
         */
        *touches = (uint16_t)(first & 0x3Fu) | ((uint16_t)second << 6);
    }
    return success;
}

static void task_cap_touch(void *param)
{
    bool enabled = true, ready = false, error_reported = false;
    uint16_t previous = 0; /* debounced touch mask */
    uint16_t history[CAP1114_DEBOUNCE_SAMPLES] = {0};
    unsigned sample = 0;
    uint16_t count_channels = 0; /* Touch events only until show_count is requested. */
    cap_touch_message_t command;
    TickType_t wait = pdMS_TO_TICKS(25); /* Allow device power-up before I2C. */
    (void)param;

    for (;;)
    {
        if (xQueueReceive(q_cap_touch, &command, wait) == pdPASS)
        {
            if (command.type == CAP_TOUCH_STATUS)
            {
                task_print("CAP touch: %s, sensor %s, last touch mask 0x%04X\r\n",
                    enabled ? "on" : "off", ready ? "ready" : "unavailable",
                    (unsigned)previous);
                task_print("CAP delta count mask: 0x%04X (bit 0=CS1, bit 13=CS14)\r\n",
                    (unsigned)count_channels);
                continue;
            }
            if (command.type == CAP_TOUCH_OFF)
            {
                enabled = false;
                wait = portMAX_DELAY;
                task_print("CAP touch monitoring off.\r\n");
                continue;
            }
            if (command.type == CAP_TOUCH_SHOW_COUNT)
            {
                if (command.channel < 1 || command.channel > 14)
                {
                    task_print("Invalid CAP channel; use CS1 through CS14.\r\n");
                    continue;
                }
                uint16_t channel_bit = (uint16_t)(1u << (command.channel - 1u));
                count_channels ^= channel_bit;
                task_print("CAP CS%u delta counts %s.\r\n", (unsigned)command.channel,
                    (count_channels & channel_bit) ? "on" : "off");
                /* Disabling counts leaves touch monitoring as it was. */
                if (!(count_channels & channel_bit))
                    continue;
            }
            else if (command.type != CAP_TOUCH_ON)
                continue;
            if (!enabled)
            {
                enabled = true;
                ready = false;
                previous = 0;
                error_reported = false;
            }
            task_print("CAP touch monitoring on.\r\n");
        }

        if (!enabled)
            continue;

        if (!ready)
        {
            ready = configure_sensor();
            if (ready)
            {
                previous = 0;
                memset(history, 0, sizeof(history));
                task_print("CAP1114 ready at 0x28; touch monitoring on.\r\n");
            }
        }

        uint16_t touches = 0;
        int delta_counts[14] = {0};
        if (!ready || !read_touches(&touches, count_channels, delta_counts))
        {
            ready = false;
            if (!error_reported)
                task_print("CAP1114 unavailable at 0x28; check wiring/power. Retrying.\r\n");
            error_reported = true;
            wait = pdMS_TO_TICKS(CAP1114_RETRY_MS);
            continue;
        }

        error_reported = false;
        history[sample++ % CAP1114_DEBOUNCE_SAMPLES] = touches;
        uint16_t all_on = 0xFFFFu, any_on = 0;
        for (unsigned i = 0; i < CAP1114_DEBOUNCE_SAMPLES; ++i)
        {
            all_on &= history[i];
            any_on |= history[i];
        }
        /* press: on in every sample; release: off in every sample */
        uint16_t stable = (uint16_t)((previous | all_on) & any_on);
        uint16_t pressed = stable & (uint16_t)~previous;
        for (unsigned channel = 0; channel < 14; ++channel)
        {
            if (pressed & (1u << channel))
            {
                task_print("CAP touch detected: CS%u\r\n", channel + 1);
                if (channel + 1 == CAP_TOUCH_RESET_CS && blackjack_reset() != pdPASS)
                    task_print("Blackjack queue full; retry.\r\n");
                if (channel + 1 == CAP_TOUCH_NEW_CS && blackjack_new_round() != pdPASS)
                    task_print("Blackjack queue full; retry.\r\n");
            }
        }
        for (unsigned channel = 0; channel < 14; ++channel)
        {
            /* every 4th poll, so the console keeps its old 200 ms rate */
            if ((count_channels & (1u << channel)) && (sample % 4u) == 0u)
                task_print("CAP CS%u delta count: %d\r\n", channel + 1, delta_counts[channel]);
        }
        previous = stable;
        wait = pdMS_TO_TICKS(CAP1114_POLL_MS);
    }
}

static BaseType_t cli_handler_cap(char *buffer, size_t length, const char *command)
{
    BaseType_t parameter_length;
    const char *parameter = FreeRTOS_CLIGetParameter(command, 1, &parameter_length);
    BaseType_t channel_length, extra_length;
    const char *channel = FreeRTOS_CLIGetParameter(command, 2, &channel_length);
    cap_touch_message_t message = {CAP_TOUCH_OFF, 0};

    if (parameter && !channel && parameter_length == 2 && strncmp(parameter, "on", 2) == 0)
        message.type = CAP_TOUCH_ON;
    else if (parameter && !channel && parameter_length == 3 && strncmp(parameter, "off", 3) == 0)
        message.type = CAP_TOUCH_OFF;
    else if (parameter && !channel && parameter_length == 6 && strncmp(parameter, "status", 6) == 0)
        message.type = CAP_TOUCH_STATUS;
    else if (parameter && parameter_length == 10 && strncmp(parameter, "show_count", 10) == 0)
    {
        if (!channel || (channel_length != 3 && channel_length != 4) ||
            (strncmp(channel, "cs", 2) != 0 && strncmp(channel, "CS", 2) != 0) ||
            channel[2] < '1' || channel[2] > '9' ||
            FreeRTOS_CLIGetParameter(command, 3, &extra_length) != NULL)
            goto usage;

        unsigned number = (unsigned)(channel[2] - '0');
        if (channel_length == 4)
        {
            if (channel[3] < '0' || channel[3] > '9')
                goto usage;
            number = number * 10u + (unsigned)(channel[3] - '0');
        }
        if (number > 14)
            goto usage;
        message.type = CAP_TOUCH_SHOW_COUNT;
        message.channel = (uint8_t)number;
    }
    else
        goto usage;

    if (xQueueSendToBack(q_cap_touch, &message, 0) != pdPASS)
        snprintf(buffer, length, "CAP touch command queue full; try again.\r\n");
    else
        snprintf(buffer, length, "CAP touch command queued.\r\n");
    return pdFALSE;

usage:
    snprintf(buffer, length, "Usage: cap <on|off|status> OR cap show_count <cs1..cs14>\r\n");
    return pdFALSE;
}

static const CLI_Command_Definition_t cap_command = {
    "cap", "\r\ncap <on|off|status>\r\ncap show_count <cs1..cs14> (toggle delta counts)\r\n",
    cli_handler_cap, -1
};

void task_cap_touch_init(void)
{
    BaseType_t result;
    q_cap_touch = xQueueCreate(8, sizeof(cap_touch_message_t));
    configASSERT(q_cap_touch != NULL);
    result = FreeRTOS_CLIRegisterCommand(&cap_command);
    configASSERT(result == pdPASS);
    result = xTaskCreate(task_cap_touch, "CAP Touch", 5 * configMINIMAL_STACK_SIZE,
        NULL, configMAX_PRIORITIES - 7, NULL);
    configASSERT(result == pdPASS);
    (void)result;
}
