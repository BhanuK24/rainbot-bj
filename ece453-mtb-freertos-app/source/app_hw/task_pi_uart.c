/**
 * @file task_pi_uart.c
 * @brief
 * Receives card messages from the Raspberry Pi over UART, hands them to the
 * blackjack task (which owns the Hi-Lo count), and acknowledges each one.
 *
 * The RX ISR only moves bytes into a stream buffer. task_pi_uart assembles
 * lines and parses them, so no parsing happens in interrupt context.
 */
#include "task_pi_uart.h"
#include "task_blackjack.h"
#include "task_console.h"
#include <stream_buffer.h>
#include <string.h>

/******************************************************************************/
/* Function Declarations                                                      */
/******************************************************************************/
static void pi_uart_isr(void *arg, cyhal_uart_event_t event);
static void task_pi_uart(void *param);
static BaseType_t cli_handler_cards(
    char *pcWriteBuffer,
    size_t xWriteBufferLen,
    const char *pcCommandString);

/******************************************************************************/
/* Global Variables                                                           */
/******************************************************************************/
static cyhal_uart_t pi_uart;
static StreamBufferHandle_t sb_pi_rx;

static uint32_t last_seq; /* only touched by task_pi_uart, plus the CLI (read-only) */

static const cyhal_uart_cfg_t pi_uart_cfg =
    {
        .data_bits = 8,
        .stop_bits = 1,
        .parity = CYHAL_UART_PARITY_NONE,
        .rx_buffer = NULL,
        .rx_buffer_size = 0};

static const CLI_Command_Definition_t xCards =
    {
        "cards",
        "\r\ncards : show the running count and last seq received from the Pi\r\n",
        cli_handler_cards,
        0};

/******************************************************************************/
/* Static Function Definitions                                                */
/******************************************************************************/

/* Drain the UART FIFO into the stream buffer */
static void pi_uart_isr(void *arg, cyhal_uart_event_t event)
{
    (void)arg;
    BaseType_t woken = pdFALSE;
    uint8_t c;

    if (event & CYHAL_UART_IRQ_RX_NOT_EMPTY)
    {
        while (cyhal_uart_readable(&pi_uart))
        {
            if (cyhal_uart_getc(&pi_uart, &c, 0) != CY_RSLT_SUCCESS)
            {
                break;
            }
            xStreamBufferSendFromISR(sb_pi_rx, &c, 1, &woken);
        }
    }
    portYIELD_FROM_ISR(woken);
}

static void reply(const char *fmt, ...)
{
    char buf[96];
    va_list args;

    va_start(args, fmt);
    size_t n = vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    if (n >= sizeof(buf))
    {
        n = sizeof(buf) - 1;
        buf[n - 1] = '\n'; /* truncated: still end the line so the Pi doesn't hang */
    }
    cyhal_uart_write(&pi_uart, buf, &n);
}

void pi_uart_notify_shuffle(void)
{
    if (sb_pi_rx != NULL) /* NULL: this build never opened the Pi UART */
    {
        reply("shuffled\n");
    }
}

/* "7S" / "10H" / "AD" -> rank (ace=1, 2..9, ten and faces=10) */
static bool parse_label(const char *s, uint8_t *rank)
{
    size_t n = strlen(s);

    if (n < 2 || n > 3 || strchr("SHDC", s[n - 1]) == NULL)
    {
        return false;
    }

    if (n == 3)
    {
        *rank = 10;
        return s[0] == '1' && s[1] == '0';
    }

    if (s[0] == 'A')
    {
        *rank = 1;
    }
    else if (strchr("JQK", s[0]) != NULL)
    {
        *rank = 10;
    }
    else if (s[0] >= '2' && s[0] <= '9')
    {
        *rank = (uint8_t)(s[0] - '0');
    }
    else
    {
        return false;
    }
    return true;
}

static void handle_line(char *line)
{
    char *save;
    char *cmd = strtok_r(line, " ", &save);
    const char *err;
    const TickType_t wait = pdMS_TO_TICKS(PI_UART_REPLY_TIMEOUT_MS);

    if (cmd == NULL)
    {
        return;
    }

    if (strcmp(cmd, "reset") == 0)
    {
        err = blackjack_shuffle(wait);
        if (err)
        {
            reply("err %s\n", err);
            return;
        }
        last_seq = 0;
        task_print_info("shoe reset");
        reply("ok 0\n");
        return;
    }

    if (strcmp(cmd, "card") == 0)
    {
        char *label = strtok_r(NULL, " ", &save);
        char *owner = strtok_r(NULL, " ", &save);
        char *seq_s = strtok_r(NULL, " ", &save);
        uint8_t rank;

        if (!label || !owner || !seq_s || !parse_label(label, &rank) ||
            (strcmp(owner, "P") != 0 && strcmp(owner, "D") != 0))
        {
            reply("err bad card line\n");
            return;
        }

        uint32_t seq = strtoul(seq_s, NULL, 10);

        /* Same seq = the Pi retrying a card we already accepted: don't deal it
         * twice. A seq that goes backwards is a Pi reboot; the card is still
         * dealt.
         * ponytail: a reboot whose new seq equals last_seq is dropped as a dup. */
        if (seq != last_seq)
        {
            err = blackjack_card_ordered(rank, wait) /* P/D tag ignored: order decides */;
            if (err)
            {
                task_print_warning("card %s %s rejected: %s", label, owner, err);
                reply("err %s\n", err);
                return; /* last_seq unchanged, so the Pi may retry this seq */
            }
            last_seq = seq;
            task_print_info("card %s %s seq=%lu", label, owner, (unsigned long)seq);
        }

        reply("ok %lu\n", (unsigned long)seq);
        return;
    }

    reply("err unknown command\n");
}

/* Assembles bytes from the ISR into lines and parses each one */
static void task_pi_uart(void *param)
{
    char line[PI_UART_LINE_MAX];
    size_t idx = 0;
    uint8_t c;

    (void)param;

    for (;;)
    {
        xStreamBufferReceive(sb_pi_rx, &c, 1, portMAX_DELAY);

        if (c == '\r')
        {
            continue;
        }

        if (c == '\n')
        {
            line[idx] = '\0';
            idx = 0;
            handle_line(line);
        }
        else if (idx < sizeof(line) - 1)
        {
            line[idx++] = (char)c;
        }
        else
        {
            idx = 0; /* line too long: drop it and resync on the next '\n' */
        }
    }
}

static BaseType_t cli_handler_cards(
    char *pcWriteBuffer,
    size_t xWriteBufferLen,
    const char *pcCommandString)
{
    (void)pcCommandString;
    configASSERT(pcWriteBuffer);

    memset(pcWriteBuffer, 0x00, xWriteBufferLen);
    snprintf(pcWriteBuffer, xWriteBufferLen, "\n\r\tcount=%d seq=%lu",
             blackjack_running_count(), (unsigned long)last_seq);

    return pdFALSE;
}

/******************************************************************************/
/* Public Function Definitions                                                */
/******************************************************************************/
void task_pi_uart_init(void)
{
    cy_rslt_t rslt;
    uint32_t actual_baud;

    /* RTOS objects first: the ISR uses the stream buffer as soon as RX is enabled */
    sb_pi_rx = xStreamBufferCreate(128, 1);
    CY_ASSERT(sb_pi_rx != NULL);

    rslt = cyhal_uart_init(&pi_uart, PI_UART_TX_PIN, PI_UART_RX_PIN, NC, NC, NULL, &pi_uart_cfg);
    CY_ASSERT(rslt == CY_RSLT_SUCCESS);

    rslt = cyhal_uart_set_baud(&pi_uart, PI_UART_BAUD, &actual_baud);
    CY_ASSERT(rslt == CY_RSLT_SUCCESS);

    cyhal_uart_register_callback(&pi_uart, pi_uart_isr, NULL);
    cyhal_uart_enable_event(
        &pi_uart,
        (cyhal_uart_event_t)CYHAL_UART_IRQ_RX_NOT_EMPTY,
        PI_UART_INT_PRIO,
        true);

    FreeRTOS_CLIRegisterCommand(&xCards);

    xTaskCreate(
        task_pi_uart,
        "Task Pi UART",
        6 * configMINIMAL_STACK_SIZE,
        NULL,
        configMAX_PRIORITIES - 6,
        NULL);
}
