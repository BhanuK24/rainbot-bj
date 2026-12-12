#ifndef TASK_BLACKJACK_H
#define TASK_BLACKJACK_H

#include "main.h"

void task_blackjack_init(void);
/* Placeholder card transport: call from a future I2C task, never an ISR.
 * Rank ace=1, 2..9, ten/J/Q/K=10. pdPASS means queued, not yet accepted.
 * Supply exactly one card per request shown by bj status. Queue order defines
 * deal order. Do not submit the same physical card twice or retry after pdPASS.
 */
BaseType_t blackjack_submit_card(uint8_t rank, TickType_t wait);

/* Owner-tagged input from the Pi camera (see bj_card_ordered() in blackjack.h).
 * Blocks until the blackjack task has processed the card. Returns NULL if it
 * was accepted, otherwise the rejection text. Call from ONE task only
 * (task_pi_uart), never an ISR. rank: ace=1, 2..9, ten/J/Q/K=10.
 */
const char *blackjack_card_ordered(uint8_t rank, TickType_t wait);

/* New shoe (same decks/penetration). NULL on success, else an error text.
 * Same calling rules as blackjack_card_ordered(). */
const char *blackjack_shuffle(TickType_t wait);

/* Same as the "bj new" console command. Never blocks; pdPASS = queued.
 * Safe from any task (not an ISR). Result is printed by the blackjack task. */
BaseType_t blackjack_new_round(void);

/* Cancel any round and reshuffle (count and card inventory reset). Never blocks;
 * pdPASS = queued. Safe from any task (not an ISR). */
BaseType_t blackjack_reset(void);

/* The IMU felt a bump: warn on screen and speaker. Never blocks. */
BaseType_t blackjack_shake(void);

/* Current Hi-Lo running count; safe to read from any task. */
int blackjack_running_count(void);

#endif
