/**
 * @file task_pi_uart.h
 * @brief
 * UART link to the Raspberry Pi (card-detection CV). The Pi sends one ASCII
 * line per detected card and the PSoC feeds it to the blackjack engine:
 *
 *   card <label> <owner> <seq>\n              e.g. "card 7S P 12"
 *   reset\n                                    new shoe (resets the count)
 *
 *   label  rank + suit letter: 2S..9S, 10S, JS, QS, KS, AS (S H D C)
 *   owner  P = card landed with the player, D = card landed with the dealer
 *          (the first D card is the up card; once the hole card is face down,
 *          the next D card is the dealer flipping it, later D cards are draws)
 *   seq    increments per accepted card; a repeat is a retry and is ignored
 *
 * Replies:
 *   ok <seq>\n             accepted
 *   err <reason>\n         rejected (wrong phase/owner, rank exhausted, ...)
 */
#ifndef __TASK_PI_UART_H__
#define __TASK_PI_UART_H__

#include "main.h"
#include "ece453_pins.h"

/* Wire the Pi to this module site (change both pins together) */
#define PI_UART_TX_PIN      MOD_2_PIN_UART_TX
#define PI_UART_RX_PIN      MOD_2_PIN_UART_RX

#define PI_UART_BAUD            115200
#define PI_UART_INT_PRIO        3
#define PI_UART_LINE_MAX        48
#define PI_UART_REPLY_TIMEOUT_MS 500

/* Call after task_blackjack_init() and before vTaskStartScheduler() */
void task_pi_uart_init(void);

/* Tell the Pi the shoe was reshuffled on this side (CS pad or console), so it
 * can forget the cards it has seen.  Sends the line "shuffled". */
void pi_uart_notify_shuffle(void);

#endif
