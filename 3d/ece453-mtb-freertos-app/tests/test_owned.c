/* Host test for bj_card_ordered() plus a manual-path regression for insurance.
 * Build/run (from ece453-mtb-freertos-app):
 *   gcc -std=c11 -Wall -Wextra -Werror -g -fsanitize=address,undefined \
 *     -DBLACKJACK_TEST_MAIN -Isource/blackjack source/blackjack/blackjack.c \
 *     tests/test_owned.c -o /tmp/test_owned && /tmp/test_owned
 * Guarded so ModusToolbox never compiles it into the firmware.
 */
#ifdef BLACKJACK_TEST_MAIN
#include "blackjack.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define P BJ_OWNER_PLAYER
#define D BJ_OWNER_DEALER

static bj_game_t g;

static void fresh(void)
{
    bj_init(&g);
    assert(bj_start(&g) == NULL);
}
static void owned(bj_owner_t o, unsigned rank)
{
    (void)o; /* tag documents intent; the engine infers owner from order */
    const char *e = bj_card_ordered(&g, rank);
    if (e) printf("unexpected error: %s\n", e);
    assert(e == NULL);
}

int main(void)
{
    /* Normal hand: P 10, D 6, P 8 -> hole reserved, player stands on 18.
     * Dealer flips 10 (16), draws 5 (21): player loses 1 unit (-2 half-units). */
    fresh();
    owned(P, 10); owned(D, 6); owned(P, 8);
    assert(g.phase == BJ_PLAYER && g.hole_unknown && g.dealt == 4);
    assert(g.running_count == 0);                 /* -1 +1 +0, hole not counted */
    assert(bj_action(&g, "stand") == NULL);
    assert(g.phase == BJ_REVEAL);
    owned(D, 10);                                 /* flip */
    assert(!g.hole_unknown && g.running_count == -1 && g.phase == BJ_DEALER);
    owned(D, 5);
    assert(g.phase == BJ_DONE && g.payout_half_units == -2);

    /* Dealer blackjack flipped during player's turn: ace up, hole ten. */
    fresh();
    owned(P, 10); owned(D, 1); owned(P, 6);
    assert(g.phase == BJ_INSURANCE);
    assert(bj_insurance(&g, false) == NULL);
    assert(g.phase == BJ_PLAYER);                 /* no peek in owned mode */
    owned(D, 10);
    assert(g.phase == BJ_DONE && g.payout_half_units == -2);
    assert(g.running_count == -2);                /* 10 A 6 10 -> -1 -1 +1 -1 */

    /* Player natural vs ten up: must wait for the flip. */
    fresh();
    owned(P, 1); owned(D, 10); owned(P, 10);
    assert(g.phase == BJ_REVEAL);
    owned(D, 7);
    assert(g.phase == BJ_DONE && g.payout_half_units == 3);

    /* Player natural vs low up card: pays at once, hole counted later. */
    fresh();
    owned(P, 1); owned(D, 6); owned(P, 10);
    assert(g.phase == BJ_DONE && g.payout_half_units == 3 && g.hole_unknown);
    assert(bj_start(&g) != NULL);                 /* unseen hole blocks next round */
    owned(D, 10);
    assert(!g.hole_unknown && bj_start(&g) == NULL);

    /* Order decides ownership: after P,D the next card is the player's 2nd;
     * once the dealer owes a card, it goes to the dealer. */
    fresh();
    owned(P, 10); owned(D, 6);
    owned(P, 4);                                  /* 3rd card = player's 2nd */
    assert(g.hands[0].count == 2 && g.dealer.count == 2 && g.phase == BJ_PLAYER);
    assert(bj_card_ordered(&g, 4) == NULL && g.dealer.count == 2); /* flip, not a player card */
    assert(!g.hole_unknown && g.dealer.cards[1] == 4);

    /* Player hit goes to the player, dealer draws go to the dealer. */
    fresh();
    owned(P, 5); owned(D, 6); owned(P, 4);
    assert(bj_action(&g, "hit") == NULL && g.phase == BJ_PLAYER_CARD);
    owned(P, 10);                                 /* hit card -> player */
    assert(g.hands[0].count == 3 && g.hands[0].cards[2] == 10);
    assert(bj_action(&g, "stand") == NULL && g.phase == BJ_REVEAL);
    owned(D, 10);                                 /* flip: 16 */
    assert(g.phase == BJ_DEALER);
    owned(D, 3);                                  /* draw -> dealer */
    assert(g.dealer.count == 3 && g.dealer.cards[2] == 3);

    /* Manual path regression: insurance net now settles at the end. */
    bj_init(&g); assert(bj_start(&g) == NULL);
    assert(!bj_card(&g, 10) && !bj_card(&g, 1) && !bj_card(&g, 9) && !bj_card(&g, 10));
    assert(g.phase == BJ_INSURANCE);
    assert(bj_insurance(&g, true) == NULL);       /* dealer BJ: ins +2, hand -2 */
    assert(g.phase == BJ_DONE && g.payout_half_units == 0);
    bj_init(&g); assert(bj_start(&g) == NULL);
    assert(!bj_card(&g, 10) && !bj_card(&g, 1) && !bj_card(&g, 8) && !bj_card(&g, 6));
    assert(bj_insurance(&g, false) == NULL && g.phase == BJ_PLAYER);
    assert(bj_action(&g, "stand") == NULL && g.phase == BJ_DEALER);
    assert(bj_card(&g, 10) == NULL);              /* soft 17 hits, makes hard 17 */
    assert(g.phase == BJ_DONE && g.payout_half_units == 2);

    printf("owned-card tests passed\n");
    return 0;
}
#endif
