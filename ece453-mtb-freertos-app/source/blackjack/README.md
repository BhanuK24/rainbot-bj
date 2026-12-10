# Microcontroller blackjack bot

The firmware runs a blackjack bot alongside the console and stepper tasks.
It counts exposed cards with Hi-Lo, chooses plays using H17 basic strategy plus
playing deviations, and selects bets from a true-count spread. **Automatic play
and deviations are enabled at boot.** Connect to UART at **115200 baud, 8N1**.

Card values are supplied manually with `bj card`, or by the Raspberry Pi camera
over UART (see "Pi camera input"). The firmware does
not generate cards, operate a card reader, or physically place bets.

## Quick start

```text
bj config 6 75
bj spread 1 1 2 4 8 12
bj new
bj card 10
bj card A
bj card 8
bj card 6
bj card 10
```

Supply initial cards in order: **player, dealer up card, player, dealer hole
card**. Here the bot declines insurance, stands on 18, and requests a dealer
card because the dealer has soft 17. The final ten makes dealer hard 17: the
player wins. Supply only requested cards; player actions are automatic.
Use `bj new` for each next round. New rounds and shuffling remain explicit.

## Strategy and deviations

The implementation uses the published
[Blackjack Apprenticeship H17 profile](https://www.blackjackapprenticeship.com/wp-content/uploads/2019/07/BJA_H17.pdf),
with double after split and no surrender. It evaluates hard totals, soft totals,
and pairs. Pair splitting takes priority over total-based deviations. When
doubling or splitting is unavailable, it uses a legal basic-strategy fallback.

`strategy.c` contains 21 playing-index rules plus insurance at TC >= +3. These
include hard-total hit/stand/double changes, soft doubles, and high-count ten
splitting. They follow the BJA H17 chart, including its RC-sign rules and
H17-specific indices; this is not an S17 Illustrious-18 table. Each decision
prints its action and whether basic strategy or an index selected it, with the
triggering condition. Surrender chart entries are excluded.

Integer true counts truncate toward zero: -0.8 becomes 0, and -1.2 becomes -1.
Positive/negative **running-count** rules use RC directly even when integer TC
is zero. For example, this profile stands on 16 versus ten at positive RC,
and hits at RC zero or below. Strategy and betting functions never consult the
hidden hole-card value.

The same H17 shoe profile is used for all configured 1..8 decks. Changing deck
count changes inventory, penetration, and TC conversion; it does not select
deck-specific or composition-dependent optimal tables. The profile is intended
for the default six-deck game.

## Automatic betting

The default initial-bet schedule is an editable policy:

| Integer true count | <=0 | +1 | +2 | +3 | +4 | >=+5 |
| --- | --- | --- | --- | --- | --- | --- |
| Initial bet in units | 1 | 1 | 2 | 4 | 8 | 12 |

`bj spread 1 1 2 4 8 12` replaces all six entries. Values must be nondecreasing
integers in 1..100. Configure between rounds. The spread survives software
shuffle and shoe reconfiguration and is restored from EEPROM at restart. Equal values
allow flat betting. The default ramp is not a bankroll-optimized/Kelly policy.

The initial wager is **locked before the first card**, using the previous
round's count. New cards never change it retroactively. Split hands inherit
the initial wager; doubling doubles only that hand's wager. Blackjack and
insurance settlement scale with the selected wager. Manual play also uses
automatic bet sizing. Status shows the locked bet and predeal TC, the ramp,
and the next bet. A next bet of zero means a shuffle is required.

Units are abstract; there is no currency amount or persistent bankroll.

## Rules and insurance

- One player versus dealer; dealer hits soft 17 and stands on hard 17.
- American hole-card game, with peek after initial dealing and any insurance
  decision. The hole card is entered but shown as `?`, excluded from RC until
  revealed. Insurance is chosen before checking whether the hole card is ten.
- Blackjack pays 3:2, ordinary wins 1:1, equal totals push, and busts lose.
- Double on any first two cards, including after splitting; draw one card only.
- Split equal values into at most four hands. All ten-valued ranks are equivalent.
- Split aces receive one card each; no resplit, hit, or double. Split 21 pays 1:1.
- Insurance wagers half the initial bet, paying 2:1 on dealer blackjack. The
  bot buys at TC >= +3 with deviations enabled and declines otherwise,
  including when the player has blackjack. Round net includes main hands and
  insurance, with half-unit precision.
- Surrender is unavailable.

## Commands

| Command | Effect |
| --- | --- |
| `bj config 6 75` | Six decks, 75% penetration; reset the shoe. |
| `bj new` | Lock the true-count bet and begin a round. |
| `bj card A`, `bj card 2`..`bj card 10` | Supply one requested card. |
| `bj card T`, `bj card J`, `bj card Q`, `bj card K` | Supply a ten-valued card. |
| `bj auto on`, `bj auto off` | Enable automatic actions or use manual play. |
| `bj deviations on`, `bj deviations off` | Enable indices or basic strategy only. |
| `bj advice` | Show the decision for a pending player/insurance action. |
| `bj spread 1 1 2 4 8 12` | Replace the six betting buckets. |
| `bj hit`, `bj stand`, `bj double`, `bj split` | Act manually with auto off. |
| `bj insurance yes`, `bj insurance no` | Resolve pending insurance manually. |
| `bj status` | Show modes, spread, hands, count, bet, and pending input. |
| `bj shuffle` | Reset inventory/counts between rounds, preserving spread/modes. |
| `bj cancel` | Abandon without settlement; retain consumed cards/count. |

Turning auto off does not undo a decision already made. To inspect advice
before acting, use `bj auto off` before entering cards, then `bj advice`.
Turning auto on applies a pending decision and continues until a card is needed
or the round ends. Disabling deviations disables count-based insurance while
leaving automatic bet sizing active.

## Shoe and count

Defaults are six decks and 75% penetration. Decks: 1..8; penetration: 1..100
percent. Configure/shuffle only between rounds. Deck settings, spread, running count and shoe inventory are saved to EEPROM
(0x1140, 41 bytes, checksummed) at each round boundary and restored at boot, so
a power cycle keeps the count. A power loss mid-round restores the last round
boundary (cards from the unfinished round are not counted). Round results are RAM only.

Hi-Lo: 2..6 add +1, 7..9 add 0, tens/aces add -1. True count is
`RC / (cards remaining / 52)`. Status displays two decimals, truncated toward
zero. Remaining cards are physical undealt cards: the hole card reduces this
denominator when dealt, but its value enters RC only on reveal.

Penetration is the fraction of the original shoe dealt. The first whole card
at or above the percentage marks the cut. Finish the round, physically
reshuffle, then `bj shuffle` before another round. Inventory rejects impossible
extra copies: four of each non-ten value and sixteen tens per deck. This is a
single-player table; other-player/burn-card events are not defined yet.

At very high penetration the shoe can empty midround. Use `bj cancel`,
physically reshuffle, then `bj shuffle`. Cancel reveals/counts an entered hole
card once, then abandons all settlement, including insurance.

## Pi camera input (UART)

The engine (`blackjack.c`) and strategy (`strategy.c`) are hardware independent.
`task_blackjack.c` owns game state and serializes commands and cards.
`task_pi_uart.c` receives cards from the Raspberry Pi CV script over a second
UART (pins in `task_pi_uart.h`, 115200 8N1) and forwards them. The protocol is
documented in `task_pi_uart.h`; in short, the Pi sends
`card <label> <P|D> <seq> <pi_count>` and gets `ok`, `sync` or `err` back.

The camera never sees the face-down hole card, so the engine uses
`bj_card_ordered()`. It decides player vs dealer from card order and game phase
(the `P`/`D` tag in the Pi line is ignored):

- Deal: player, dealer up card, player. The hole card is then reserved (dealt,
  not counted) and play continues.
- The next dealer card after that is the dealer flipping the hole card; it is
  counted then. Later dealer cards are draws.
- There is no dealer peek. If the flip shows dealer blackjack mid-round the round
  ends at once and a doubled or split wager is lost in full. A player natural
  against an ace or ten waits (`BJ_REVEAL`) for the flip.
- A round whose hole card was never shown blocks `bj new` until it is seen or
  the shoe is shuffled, so the count cannot silently drift.

The manual `bj card` console path and the older `blackjack_submit_card()` keep
working; do not mix them with owner-tagged input within one round. The Pi's
`count` is only a cross-check: the engine's running count is authoritative.

Other front ends can use `bj_decide(game, deviations)` and
`bj_apply_decision(game, decision)` on exclusively owned game state. `bj_start`
handles automatic betting independently of the strategy module.

## Validation

Build firmware with `make -j8 build`. Host tests exercise settlement, independent
basic-strategy chart rows, all implemented index boundaries, RC-sign rules,
hidden-card independence, bet buckets/locking, scaled split/double/BJ payouts,
insurance, illegal input, and automated shoes across 1..8 decks:

```sh
gcc -std=c11 -Wall -Wextra -Werror -pedantic -g \
  -fsanitize=address,undefined -DBLACKJACK_TEST_MAIN -Isource/blackjack \
  source/blackjack/blackjack.c source/blackjack/strategy.c \
  tests/test_blackjack.c -o build/test_blackjack
./build/test_blackjack
```

Tests compile only with `BLACKJACK_TEST_MAIN`. Owner-tagged (camera) input has
its own host test, `tests/test_owned.c`; its build line is in the file header.
Pi UART operation still needs board verification.
