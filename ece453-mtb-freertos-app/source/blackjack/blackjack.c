#include "blackjack.h"
#include <stddef.h>
#include <string.h>

static bool between_rounds(const bj_game_t *g)
{
    return g->phase == BJ_IDLE || g->phase == BJ_DONE;
}

static int tag(unsigned rank)
{
    return rank >= 2 && rank <= 6 ? 1 : (rank == 1 || rank == 10 ? -1 : 0);
}

unsigned bj_total(const bj_hand_t *h, bool *soft)
{
    unsigned total = 0, aces = 0;
    for (unsigned i = 0; i < h->count; ++i)
    {
        total += h->cards[i];
        aces += h->cards[i] == 1;
    }
    *soft = aces != 0 && total + 10 <= 21;
    return total + (*soft ? 10 : 0);
}

static unsigned total(const bj_hand_t *h)
{
    bool soft;
    return bj_total(h, &soft);
}

static bool natural(const bj_hand_t *h)
{
    return !h->split && h->count == 2 && total(h) == 21;
}

unsigned bj_cards_remaining(const bj_game_t *g)
{
    return g->decks * 52u - g->dealt;
}

int bj_true_count_x100(const bj_game_t *g)
{
    unsigned left = bj_cards_remaining(g);
    return left ? g->running_count * 5200 / (int)left : 0;
}

int bj_true_count(const bj_game_t *g)
{
    unsigned left = bj_cards_remaining(g);
    return left ? g->running_count * 52 / (int)left : 0;
}

unsigned bj_next_bet(const bj_game_t *g)
{
    if (bj_shuffle_due(g) || bj_cards_remaining(g) < 4) return 0;
    int tc = bj_true_count(g);
    unsigned bucket = tc <= 0 ? 0u : (tc >= 5 ? 5u : (unsigned)tc);
    return g->spread[bucket];
}

bool bj_set_spread(bj_game_t *g, const uint16_t units[BJ_BET_BUCKETS])
{
    if (!between_rounds(g) || units == NULL) return false;
    for (unsigned i = 0; i < BJ_BET_BUCKETS; ++i)
        if (units[i] < 1 || units[i] > BJ_MAX_BET_UNITS ||
            (i > 0 && units[i] < units[i - 1])) return false;
    memcpy(g->spread, units, sizeof(g->spread));
    return true;
}

bool bj_shuffle_due(const bj_game_t *g)
{
    return g->dealt * 100u >= g->decks * 52u * g->penetration;
}

bool bj_configure(bj_game_t *g, unsigned decks, unsigned penetration)
{
    if (!between_rounds(g) || decks < 1 || decks > 8 ||
        penetration < 1 || penetration > 100)
        return false;
    uint16_t spread[BJ_BET_BUCKETS] = {1, 1, 2, 4, 8, 12};
    if (g->spread[0] != 0) memcpy(spread, g->spread, sizeof(spread));
    memset(g, 0, sizeof(*g));
    memcpy(g->spread, spread, sizeof(spread));
    g->decks = (uint8_t)decks;
    g->penetration = (uint8_t)penetration;
    for (unsigned i = 1; i <= 10; ++i)
        g->remaining[i] = (uint16_t)(decks * (i == 10 ? 16 : 4));
    return true;
}

void bj_init(bj_game_t *g)
{
    memset(g, 0, sizeof(*g));
    (void)bj_configure(g, BJ_DEFAULT_DECKS, BJ_DEFAULT_PENETRATION);
}

bool bj_shuffle(bj_game_t *g)
{
    return bj_configure(g, g->decks, g->penetration);
}

static void reveal(bj_game_t *g)
{
    if (!g->hole_revealed && !g->hole_unknown)
    {
        g->running_count += tag(g->dealer.cards[1]);
        g->hole_revealed = true;
    }
}

static void settle(bj_game_t *g)
{
    unsigned d = total(&g->dealer);
    /* Insurance pays 2:1 on the half-bet if the dealer has blackjack. Settled
     * here, not when taken, because the hole card may still be unseen then. */
    g->insurance_net_half_units = natural(&g->dealer)
        ? 2 * (int32_t)g->insurance_half_units : -(int32_t)g->insurance_half_units;
    g->payout_half_units = g->insurance_net_half_units;
    for (unsigned i = 0; i < g->hand_count; ++i)
    {
        bj_hand_t *h = &g->hands[i];
        unsigned p = total(h);
        if (p > 21)
            h->result = BJ_LOSS;
        else if (natural(&g->dealer))
            h->result = natural(h) ? BJ_PUSH : BJ_LOSS;
        else if (natural(h))
            h->result = BJ_BLACKJACK;
        else if (d > 21 || p > d)
            h->result = BJ_WIN;
        else
            h->result = p == d ? BJ_PUSH : BJ_LOSS;
        if (h->result == BJ_BLACKJACK)
            g->payout_half_units += 3 * h->wager;
        else if (h->result == BJ_WIN)
            g->payout_half_units += 2 * h->wager;
        else if (h->result == BJ_LOSS)
            g->payout_half_units -= 2 * h->wager;
    }
    g->phase = BJ_DONE;
}

static void dealer_turn(bj_game_t *g)
{
    bool live = false, soft;
    for (unsigned i = 0; i < g->hand_count; ++i)
        live |= total(&g->hands[i]) <= 21 && !natural(&g->hands[i]);
    if (g->hole_unknown)
    {
        if (live) g->phase = BJ_REVEAL; /* wait for the dealer to flip the hole card */
        else settle(g);                 /* nothing left to beat, no need to see it */
        return;
    }
    reveal(g);
    unsigned d = bj_total(&g->dealer, &soft);
    if (!live || d > 17 || (d == 17 && !soft))
        settle(g);
    else
        g->phase = BJ_DEALER; /* H17: hit all totals <17 and soft 17. */
}

static void next_hand(bj_game_t *g)
{
    if (++g->active == g->hand_count)
        dealer_turn(g);
    else
        g->phase = g->hands[g->active].count == 1 ? BJ_SPLIT_CARD : BJ_PLAYER;
}

const char *bj_start(bj_game_t *g)
{
    if (!between_rounds(g)) return "Round already active.";
    if (g->hole_unknown) return "Dealer hole card not seen yet; show it or shuffle.";
    if (bj_shuffle_due(g) || bj_cards_remaining(g) < 4)
        return "Shuffle required before the next round.";
    memset(g->hands, 0, sizeof(g->hands));
    memset(&g->dealer, 0, sizeof(g->dealer));
    g->hand_count = 1;
    g->active = g->deal_index = 0;
    g->hole_revealed = false;
    g->payout_half_units = 0;
    g->insurance_half_units = 0;
    g->insurance_net_half_units = 0;
    g->round_bet_true_count = bj_true_count(g);
    g->round_bet = (uint16_t)bj_next_bet(g);
    g->hands[0].wager = g->round_bet;
    g->phase = BJ_DEAL;
    return NULL;
}

void bj_cancel(bj_game_t *g)
{
    if (g->dealer.count >= 2) reveal(g);
    g->phase = BJ_IDLE;
    g->payout_half_units = 0;
    g->insurance_half_units = 0;
    g->insurance_net_half_units = 0;
}

const char *bj_action(bj_game_t *g, const char *action)
{
    if (g->phase != BJ_PLAYER) return "No player action is pending.";
    bj_hand_t *h = &g->hands[g->active];
    if (strcmp(action, "stand") == 0)
        next_hand(g);
    else if (strcmp(action, "hit") == 0)
        g->phase = BJ_PLAYER_CARD;
    else if (strcmp(action, "double") == 0)
    {
        if (h->count != 2 || h->split_aces) return "Double requires two cards.";
        h->wager *= 2;
        g->phase = BJ_DOUBLE_CARD;
    }
    else if (strcmp(action, "split") == 0)
    {
        if (h->count != 2 || h->cards[0] != h->cards[1] || h->split_aces ||
            g->hand_count == BJ_MAX_HANDS)
            return "Split requires a pair, fewer than four hands, and no split aces.";
        /* Insert the new hand directly after the active hand. */
        for (unsigned i = g->hand_count; i > g->active + 1u; --i)
            g->hands[i] = g->hands[i - 1];
        bj_hand_t *other = &g->hands[g->active + 1];
        memset(other, 0, sizeof(*other));
        other->cards[0] = h->cards[1];
        other->count = 1;
        other->wager = g->round_bet;
        other->split = h->split = true;
        other->split_aces = h->split_aces = h->cards[0] == 1;
        h->count = 1;
        ++g->hand_count;
        g->phase = BJ_SPLIT_CARD;
    }
    else return "Unknown player action.";
    return NULL;
}

static void finish_initial_deal(bj_game_t *g)
{
    if (g->hole_unknown)
    {
        /* No peek is possible with a face-down camera view. Only a player
         * natural needs the hole card (dealer could match with an A or ten up). */
        unsigned up = g->dealer.cards[0];
        if (!natural(&g->hands[0])) g->phase = BJ_PLAYER;
        else if (up == 1 || up == 10) g->phase = BJ_REVEAL;
        else settle(g);
        return;
    }
    /* Peek only after the insurance decision has been made. */
    if (natural(&g->dealer) || natural(&g->hands[0]))
    {
        reveal(g);
        settle(g);
    }
    else g->phase = BJ_PLAYER;
}

const char *bj_insurance(bj_game_t *g, bool take)
{
    if (g->phase != BJ_INSURANCE) return "No insurance decision is pending.";
    g->insurance_half_units = take ? g->round_bet : 0;
    finish_initial_deal(g);
    return NULL;
}

const char *bj_card(bj_game_t *g, unsigned rank)
{
    bj_phase_t phase = g->phase;
    bool initial = phase == BJ_DEAL;
    if (!initial && phase != BJ_PLAYER_CARD && phase != BJ_DOUBLE_CARD &&
        phase != BJ_SPLIT_CARD && phase != BJ_DEALER)
        return "No card requested; start a round or choose an action.";
    if (rank < 1 || rank > 10) return "Card rank must be 1..10 (ace=1).";
    if (bj_cards_remaining(g) == 0) return "Shoe empty; cancel the round, then shuffle.";
    if (g->remaining[rank] == 0) return "That rank is exhausted; card rejected.";
    bj_hand_t *h = (phase == BJ_DEALER || (initial && (g->deal_index & 1)))
                       ? &g->dealer : &g->hands[g->active];
    if (h->count == BJ_MAX_CARDS) return "Hand capacity reached; card rejected.";
    h->cards[h->count++] = (uint8_t)rank;
    --g->remaining[rank];
    ++g->dealt;
    if (!(initial && g->deal_index == 3)) g->running_count += tag(rank);
    if (initial)
    {
        if (++g->deal_index == 4)
        {
            if (g->dealer.cards[0] == 1) g->phase = BJ_INSURANCE;
            else finish_initial_deal(g);
        }
    }
    else if (phase == BJ_DEALER) dealer_turn(g);
    else if (phase == BJ_DOUBLE_CARD || h->split_aces || total(h) >= 21)
        next_hand(g);
    else g->phase = BJ_PLAYER;
    return NULL;
}

/* The dealer flipped the hole card: count it now and resolve what was waiting. */
static const char *reveal_hole(bj_game_t *g, unsigned rank)
{
    if (g->remaining[rank] == 0) return "That rank is exhausted; card rejected.";
    g->dealer.cards[1] = (uint8_t)rank;
    --g->remaining[rank]; /* already counted in g->dealt when it was reserved */
    g->running_count += tag(rank);
    g->hole_unknown = false;
    g->hole_revealed = true;
    switch (g->phase)
    {
    case BJ_REVEAL:
        dealer_turn(g);
        break;
    case BJ_INSURANCE: case BJ_PLAYER: case BJ_PLAYER_CARD:
    case BJ_DOUBLE_CARD: case BJ_SPLIT_CARD:
        /* ponytail: dealer blackjack flipped mid-round ends it at once; a
         * doubled/split wager is then lost in full (no peek refund). */
        if (natural(&g->dealer)) settle(g);
        break;
    default: /* round already settled: the card is only counted */
        break;
    }
    return NULL;
}

const char *bj_card_ordered(bj_game_t *g, unsigned rank)
{
    bj_phase_t phase = g->phase;
    /* Owner comes from card order, not camera position: deal order is player,
     * dealer, player (hole card reserved), then player hits / dealer flip+draws. */
    bj_owner_t owner = BJ_OWNER_DEALER;
    if (phase == BJ_DEAL)
        owner = (g->deal_index & 1) ? BJ_OWNER_DEALER : BJ_OWNER_PLAYER;
    else if (phase == BJ_PLAYER_CARD || phase == BJ_DOUBLE_CARD || phase == BJ_SPLIT_CARD)
        owner = BJ_OWNER_PLAYER;
    if (rank < 1 || rank > 10) return "Card rank must be 1..10 (ace=1).";

    if (owner == BJ_OWNER_DEALER && g->hole_unknown && g->dealer.count >= 2)
        return reveal_hole(g, rank);

    if (phase == BJ_DEAL)
    {
        bj_hand_t *h = owner == BJ_OWNER_PLAYER ? &g->hands[0] : &g->dealer;
        if (h->count >= (owner == BJ_OWNER_PLAYER ? 2 : 1))
            return owner == BJ_OWNER_PLAYER ? "Player already has two cards."
                                            : "Dealer up card already dealt.";
        if (g->remaining[rank] == 0) return "That rank is exhausted; card rejected.";
        h->cards[h->count++] = (uint8_t)rank;
        --g->remaining[rank];
        ++g->dealt;
        g->running_count += tag(rank);
        ++g->deal_index;
        if (g->hands[0].count == 2 && g->dealer.count == 1)
        {
            /* Reserve the face-down hole card: dealt, but rank and count unknown. */
            g->dealer.cards[g->dealer.count++] = 0;
            ++g->dealt;
            g->deal_index = 4;
            g->hole_unknown = true;
            if (g->dealer.cards[0] == 1) g->phase = BJ_INSURANCE;
            else finish_initial_deal(g);
        }
        return NULL;
    }

    bool dealer_card = phase == BJ_DEALER;
    bool player_card = phase == BJ_PLAYER_CARD || phase == BJ_DOUBLE_CARD ||
                       phase == BJ_SPLIT_CARD;
    if ((dealer_card && owner != BJ_OWNER_DEALER) ||
        (player_card && owner != BJ_OWNER_PLAYER))
        return "Card owner does not match the requested card.";
    return bj_card(g, rank);
}

const char *bj_prompt(const bj_game_t *g)
{
    static const char *const deal[] = {
        "Card requested: player first.", "Card requested: dealer up card.",
        "Card requested: player second.", "Card requested: dealer hole card (hidden)."
    };
    switch (g->phase)
    {
    case BJ_INSURANCE: return "Choose insurance yes or no before dealer peek.";
    case BJ_DEAL: return deal[g->deal_index];
    case BJ_PLAYER: return "Choose hit, stand, double, or split.";
    case BJ_PLAYER_CARD: return "Card requested: player hit.";
    case BJ_DOUBLE_CARD: return "Card requested: double (one card only).";
    case BJ_SPLIT_CARD: return "Card requested: split hand.";
    case BJ_DEALER: return "Card requested: dealer (H17).";
    case BJ_REVEAL: return "Waiting for the dealer to flip the hole card.";
    case BJ_DONE: return "Round complete. Use new, or shuffle if due.";
    default: return "Use new to start a round.";
    }
}
