#include "strategy.h"
#include <stddef.h>

/* Source profile: Blackjack Apprenticeship H17, 2018:
 * https://www.blackjackapprenticeship.com/wp-content/uploads/2019/07/BJA_H17.pdf
 * The profile has RC-sign rules as well as integer-TC rules. Do not substitute
 * S17 Illustrious-18 indices (notably 10vA, 16v9) or round away RC-sign rules.
 * Surrender is unavailable in this game's rules, so surrender rows are omitted.
 */
typedef enum { HARD, SOFT, TENS } hand_kind_t;
typedef enum { TC_GE, TC_LE, RC_NEGATIVE, RC_POSITIVE } trigger_t;
typedef struct {
    hand_kind_t kind;
    unsigned total, up;
    trigger_t trigger;
    int index;
    bj_bot_action_t action;
    const char *reason;
} index_rule_t;

static const index_rule_t indices[] = {
    {HARD, 8, 6, TC_GE, 2, BJ_BOT_DOUBLE, "8 v 6: TC >= +2"},
    {HARD, 9, 2, TC_GE, 1, BJ_BOT_DOUBLE, "9 v 2: TC >= +1"},
    {HARD, 9, 7, TC_GE, 3, BJ_BOT_DOUBLE, "9 v 7: TC >= +3"},
    {HARD, 10, 10, TC_GE, 4, BJ_BOT_DOUBLE, "10 v T: TC >= +4"},
    {HARD, 10, 1, TC_GE, 3, BJ_BOT_DOUBLE, "10 v A: TC >= +3"},
    {HARD, 12, 2, TC_GE, 3, BJ_BOT_STAND, "12 v 2: TC >= +3"},
    {HARD, 12, 3, TC_GE, 2, BJ_BOT_STAND, "12 v 3: TC >= +2"},
    {HARD, 12, 4, RC_NEGATIVE, 0, BJ_BOT_HIT, "12 v 4: negative RC"},
    {HARD, 13, 2, TC_LE, -1, BJ_BOT_HIT, "13 v 2: TC <= -1"},
    {HARD, 15, 10, TC_GE, 4, BJ_BOT_STAND, "15 v T: TC >= +4"},
    {HARD, 15, 1, TC_GE, 5, BJ_BOT_STAND, "15 v A: TC >= +5"},
    {HARD, 16, 9, TC_GE, 4, BJ_BOT_STAND, "16 v 9: TC >= +4"},
    {HARD, 16, 10, RC_POSITIVE, 0, BJ_BOT_STAND, "16 v T: positive RC"},
    {HARD, 16, 1, TC_GE, 3, BJ_BOT_STAND, "16 v A: TC >= +3"},
    {SOFT, 17, 2, TC_GE, 1, BJ_BOT_DOUBLE, "soft 17 v 2: TC >= +1"},
    {SOFT, 19, 4, TC_GE, 3, BJ_BOT_DOUBLE, "soft 19 v 4: TC >= +3"},
    {SOFT, 19, 5, TC_GE, 1, BJ_BOT_DOUBLE, "soft 19 v 5: TC >= +1"},
    {SOFT, 19, 6, RC_NEGATIVE, 0, BJ_BOT_STAND, "soft 19 v 6: negative RC"},
    {TENS, 20, 4, TC_GE, 6, BJ_BOT_SPLIT, "T,T v 4: TC >= +6"},
    {TENS, 20, 5, TC_GE, 5, BJ_BOT_SPLIT, "T,T v 5: TC >= +5"},
    {TENS, 20, 6, TC_GE, 4, BJ_BOT_SPLIT, "T,T v 6: TC >= +4"}
};

static bool can_split(const bj_game_t *g, const bj_hand_t *h)
{
    return h->count == 2 && h->cards[0] == h->cards[1] &&
           !h->split_aces && g->hand_count < BJ_MAX_HANDS;
}

static bj_bot_action_t basic(const bj_game_t *g, const bj_hand_t *h, unsigned p,
                             bool soft, unsigned up)
{
    bool double_ok = h->count == 2 && !h->split_aces;
    if (can_split(g, h))
    {
        unsigned pair = h->cards[0];
        if (pair == 1 || pair == 8 ||
            ((pair == 2 || pair == 3 || pair == 7) && up >= 2 && up <= 7) ||
            (pair == 4 && (up == 5 || up == 6)) ||
            (pair == 6 && up >= 2 && up <= 6) ||
            (pair == 9 && ((up >= 2 && up <= 6) || up == 8 || up == 9)))
            return BJ_BOT_SPLIT;
    }
    if (soft)
    {
        bool want_double =
            ((p == 13 || p == 14) && up >= 5 && up <= 6) ||
            ((p == 15 || p == 16) && up >= 4 && up <= 6) ||
            (p == 17 && up >= 3 && up <= 6) ||
            (p == 18 && up >= 2 && up <= 6) || (p == 19 && up == 6);
        if (want_double && double_ok) return BJ_BOT_DOUBLE;
        if (p >= 19 || (p == 18 && up >= 2 && up <= 8)) return BJ_BOT_STAND;
        return BJ_BOT_HIT;
    }
    if (double_ok && (p == 11 || (p == 10 && up >= 2 && up <= 9) ||
                                 (p == 9 && up >= 3 && up <= 6)))
        return BJ_BOT_DOUBLE;
    if (p >= 17 || (p >= 13 && up >= 2 && up <= 6) ||
                   (p == 12 && up >= 4 && up <= 6)) return BJ_BOT_STAND;
    return BJ_BOT_HIT;
}

bj_decision_t bj_decide(const bj_game_t *g, bool deviations)
{
    bj_decision_t decision = {BJ_BOT_NONE, false, "No decision pending"};
    int tc = bj_true_count(g);
    if (g->phase == BJ_INSURANCE)
    {
        bool take = deviations && tc >= 3;
        decision.action = take ? BJ_BOT_INSURE : BJ_BOT_DECLINE_INSURANCE;
        decision.deviation = take;
        decision.reason = take ? "insurance: TC >= +3" : "decline insurance";
        return decision;
    }
    if (g->phase != BJ_PLAYER) return decision;
    const bj_hand_t *h = &g->hands[g->active];
    bool soft;
    unsigned p = bj_total(h, &soft), up = g->dealer.cards[0];
    decision.action = basic(g, h, p, soft, up);
    decision.reason = "H17 basic strategy";
    /* Splitting pairs takes priority over total-dependent index plays. */
    if (!deviations || decision.action == BJ_BOT_SPLIT) return decision;
    for (unsigned i = 0; i < sizeof(indices) / sizeof(indices[0]); ++i)
    {
        const index_rule_t *r = &indices[i];
        if (r->total != p || r->up != up ||
            (r->kind == SOFT && !soft) || (r->kind == HARD && soft) ||
            (r->kind == TENS && (h->count != 2 || h->cards[0] != 10 || h->cards[1] != 10)))
            continue;
        bool triggered = r->trigger == TC_GE ? tc >= r->index :
                         r->trigger == TC_LE ? tc <= r->index :
                         r->trigger == RC_NEGATIVE ? g->running_count < 0 : g->running_count > 0;
        if (!triggered || (r->action == BJ_BOT_DOUBLE && h->count != 2) ||
            (r->action == BJ_BOT_SPLIT && !can_split(g, h))) continue;
        decision.action = r->action;
        decision.deviation = true;
        decision.reason = r->reason;
        break;
    }
    return decision;
}

const char *bj_bot_action_name(bj_bot_action_t action)
{
    static const char *const names[] = {"none", "hit", "stand", "double", "split",
                                       "insurance yes", "insurance no"};
    return (unsigned)action < sizeof(names) / sizeof(names[0]) ? names[action] : "invalid";
}

const char *bj_apply_decision(bj_game_t *g, bj_decision_t decision)
{
    if (decision.action == BJ_BOT_INSURE || decision.action == BJ_BOT_DECLINE_INSURANCE)
        return bj_insurance(g, decision.action == BJ_BOT_INSURE);
    if (decision.action >= BJ_BOT_HIT && decision.action <= BJ_BOT_SPLIT)
        return bj_action(g, bj_bot_action_name(decision.action));
    return "No valid bot decision to apply.";
}
