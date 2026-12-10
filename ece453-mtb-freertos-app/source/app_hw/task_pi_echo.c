/**
 * @file task_pi_echo.c
 * @brief RX ISR -> stream buffer -> console, raw. No parsing, no replies.
 */
#include "task_pi_echo.h"
#include "task_console.h"
#include <stream_buffer.h>

#define ECHO_CHUNK 48 /* x2 for \n -> \r\n must stay < DEBUG_MESSAGE_MAX_LEN */

static cyhal_uart_t echo_uart;
static StreamBufferHandle_t sb_echo;

static const cyhal_uart_cfg_t echo_cfg = {
    .data_bits = 8,
    .stop_bits = 1,
    .parity = CYHAL_UART_PARITY_NONE,
    .rx_buffer = NULL,
    .rx_buffer_size = 0};

static void echo_isr(void *arg, cyhal_uart_event_t event)
{
    (void)arg;
    BaseType_t woken = pdFALSE;
    uint8_t c;

    if (event & CYHAL_UART_IRQ_RX_NOT_EMPTY)
    {
        while (cyhal_uart_readable(&echo_uart) &&
               cyhal_uart_getc(&echo_uart, &c, 0) == CY_RSLT_SUCCESS)
        {
            xStreamBufferSendFromISR(sb_echo, &c, 1, &woken);
        }
    }
    portYIELD_FROM_ISR(woken);
}

static void task_pi_echo(void *param)
{
    uint8_t in[ECHO_CHUNK];
    char out[2 * ECHO_CHUNK + 1];

    (void)param;

    for (;;)
    {
        size_t n = xStreamBufferReceive(sb_echo, in, sizeof(in), portMAX_DELAY);
        size_t o = 0;

        for (size_t i = 0; i < n; i++)
        {
            if (in[i] == '\n')
            {
                out[o++] = '\r'; /* console is a terminal: needs CR+LF */
            }
            if (in[i] != '\r' && in[i] != '\0')
            {
                out[o++] = (char)in[i];
            }
        }
        out[o] = '\0';
        task_print("%s", out); /* "none" type: raw, no prefix or newline */
    }
}

void task_pi_echo_init(void)
{
    cy_rslt_t rslt;
    uint32_t actual_baud;

    sb_echo = xStreamBufferCreate(256, 1);
    CY_ASSERT(sb_echo != NULL);

    rslt = cyhal_uart_init(&echo_uart, PI_UART_TX_PIN, PI_UART_RX_PIN, NC, NC, NULL, &echo_cfg);
    CY_ASSERT(rslt == CY_RSLT_SUCCESS);

    rslt = cyhal_uart_set_baud(&echo_uart, PI_UART_BAUD, &actual_baud);
    CY_ASSERT(rslt == CY_RSLT_SUCCESS);

    cyhal_uart_register_callback(&echo_uart, echo_isr, NULL);
    cyhal_uart_enable_event(&echo_uart, (cyhal_uart_event_t)CYHAL_UART_IRQ_RX_NOT_EMPTY,
                            PI_UART_INT_PRIO, true);

    xTaskCreate(task_pi_echo, "Task Pi Echo", 6 * configMINIMAL_STACK_SIZE, NULL,
                configMAX_PRIORITIES - 6, NULL);
}
