#ifndef BLACKJACK_STRATEGY_H
#define BLACKJACK_STRATEGY_H

#include "blackjack.h"

typedef enum {
    BJ_BOT_NONE, BJ_BOT_HIT, BJ_BOT_STAND, BJ_BOT_DOUBLE, BJ_BOT_SPLIT,
    BJ_BOT_INSURE, BJ_BOT_DECLINE_INSURANCE
} bj_bot_action_t;
typedef struct {
    bj_bot_action_t action;
    bool deviation;
    const char *reason;
} bj_decision_t;

/* H17/DAS/no-surrender shoe strategy. The BJA H17 index profile is used for
 * every configured deck count, not deck-specific/composition-optimal tables.
 * Reads visible hand/upcard and count only, never the dealer hole-card value.
 */
bj_decision_t bj_decide(const bj_game_t *game, bool deviations);
const char *bj_bot_action_name(bj_bot_action_t action);
const char *bj_apply_decision(bj_game_t *game, bj_decision_t decision);

#endif
