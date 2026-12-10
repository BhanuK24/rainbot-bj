#ifndef BLACKJACK_H
#define BLACKJACK_H

#include <stdbool.h>
#include <stdint.h>

#define BJ_MAX_HANDS 4
#define BJ_MAX_CARDS 32
#define BJ_DEFAULT_DECKS 6
#define BJ_DEFAULT_PENETRATION 75
#define BJ_BET_BUCKETS 6
#define BJ_MAX_BET_UNITS 100

/* Ranks: ace=1, 2..9, and all ten-valued cards=10. No heap allocation. */
typedef enum {
    BJ_IDLE, BJ_DEAL, BJ_PLAYER, BJ_PLAYER_CARD, BJ_DOUBLE_CARD,
    BJ_SPLIT_CARD, BJ_DEALER, BJ_DONE, BJ_INSURANCE,
    BJ_REVEAL /* waiting for the dealer to flip the hole card (owner-tagged input) */
} bj_phase_t;
/* Internal: who a card belongs to. See bj_card_ordered(). */
typedef enum { BJ_OWNER_PLAYER, BJ_OWNER_DEALER } bj_owner_t;
typedef enum { BJ_PLAYING, BJ_LOSS, BJ_PUSH, BJ_WIN, BJ_BLACKJACK } bj_result_t;
typedef struct {
    uint8_t cards[BJ_MAX_CARDS];
    uint8_t count;
    uint16_t wager; /* Base betting units; doubled on a double-down. */
    bool split;
    bool split_aces;
    bj_result_t result;
} bj_hand_t;
typedef struct {
    uint8_t decks, penetration;
    uint16_t dealt, remaining[11];
    int16_t running_count;
    bj_phase_t phase;
    bj_hand_t hands[BJ_MAX_HANDS], dealer;
    uint8_t hand_count, active, deal_index;
    bool hole_revealed;
    bool hole_unknown; /* hole card dealt face down, rank not seen yet */
    uint16_t spread[BJ_BET_BUCKETS]; /* TC <=0, +1, +2, +3, +4, >=+5. */
    uint16_t round_bet, insurance_half_units;
    int round_bet_true_count;
    int32_t insurance_net_half_units;
    int32_t payout_half_units; /* Includes insurance; +3 means +1.5 units. */
} bj_game_t;

void bj_init(bj_game_t *game);
/* Config/shuffle only between rounds. Config starts a fresh shoe. */
bool bj_configure(bj_game_t *game, unsigned decks, unsigned penetration);
bool bj_shuffle(bj_game_t *game);
bool bj_shuffle_due(const bj_game_t *game);
unsigned bj_cards_remaining(const bj_game_t *game);
int bj_true_count_x100(const bj_game_t *game);
/* Integer indices truncate toward zero. No hidden card value is consulted. */
int bj_true_count(const bj_game_t *game);
unsigned bj_next_bet(const bj_game_t *game); /* 0 when shuffle required. */
bool bj_set_spread(bj_game_t *game, const uint16_t units[BJ_BET_BUCKETS]);
unsigned bj_total(const bj_hand_t *hand, bool *soft);
/* Returns a human-readable error, or NULL on success. */
const char *bj_start(bj_game_t *game);
/* Abandon a round without settlement; exposed/consumed cards stay in shoe count. */
void bj_cancel(bj_game_t *game);
const char *bj_action(bj_game_t *game, const char *action);
const char *bj_card(bj_game_t *game, unsigned rank);
/* Camera input in the order cards become visible: player, dealer up card,
 * player. The face-down hole card is then reserved automatically (dealt, but
 * not counted). Owner is inferred from that order and the phase: a card while
 * the player is hitting/doubling/splitting is the player's; otherwise it is the
 * dealer's (the hole-card flip first, then draws). Returns NULL or an error
 * string. Do not mix with bj_card() inside one round.
 */
const char *bj_card_ordered(bj_game_t *game, unsigned rank);
const char *bj_insurance(bj_game_t *game, bool take);
const char *bj_prompt(const bj_game_t *game);

#endif
