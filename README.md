# Rainbot: blackjack-playing robot

A Raspberry Pi watches the table with a camera and tells a PSoC 6 which cards
appeared. The PSoC counts cards (Hi-Lo), decides the play (H17 basic strategy
plus count deviations), and picks the bet size. **Right now the decisions only
print to the PSoC console. Nothing physical acts on them yet** (see
"What still needs to be built").

```
 camera --> Pi (YOLO card detector) --UART--> PSoC 6 (count, strategy, bet) --> console text
            rainbot-pi/run_yolo_cards.py      ece453-mtb-freertos-app/
```

## Repo layout

| Path | What |
| --- | --- |
| `rainbot-pi/run_yolo_cards.py` | Pi client: camera, detection, card tracking, UART to the PSoC |
| `rainbot-pi/run_yolo_cards_demo.py` | Old detector-only demo (prints cards, sends nothing) |
| `rainbot-pi/models/playing_cards.onnx` | Trained YOLO card model (52 classes, e.g. `10H`, `AS`) |
| `ece453-mtb-freertos-app/source/blackjack/` | Game engine and strategy (hardware independent) |
| `ece453-mtb-freertos-app/source/app_hw/task_blackjack.*` | FreeRTOS task that owns game state and the `bj` console command |
| `ece453-mtb-freertos-app/source/app_hw/task_pi_uart.*` | UART receiver for Pi messages; the protocol is documented in `task_pi_uart.h` |
| `ece453-mtb-freertos-app/source/blackjack/README.md` | Full rules, strategy, betting and command reference |

## How a round works today

1. **Reshuffle** (new shoe): on the Pi type `r` + Enter, or on the PSoC run
   `bj shuffle`. This resets the count.
2. **Start a round:** on the PSoC console run `bj new`. This locks the bet from
   the current true count. **The Pi does not do this; it is a manual step.**
3. **Deal.** The Pi watches the table. Once a card has been seen for 3
   frames (~1.6 s) it is sent once to the PSoC as
   `card <label> <P|D> <seq> <pi_count>`.
   - The Pi decides the owner from where the card sits in the frame: one half is
     the dealer (`D`), the other the player (`P`). The split is a fraction of the
     frame (`--split`, default 0.5 of the height).
   - Deal order the engine expects: player, dealer up card, player. The dealer's
     face-down hole card is never seen; it is reserved and counted only when the
     dealer flips it (the next `D` card). Later `D` cards are draws.
4. **Bot decides.** After each card the engine prints its action
   (hit / stand / double / split / insurance), the reason, the running and true
   count, and the hand totals. It then asks for the next card it needs.
5. **Round ends** with a result and net units. Repeat from step 2.

The PSoC replies `ok <seq>`, `sync <seq> <count>` or `err <reason>`. The
PSoC's count is authoritative: on `sync` the Pi adopts it. On `err` (for example
a card in the wrong phase) the Pi logs it and drops the card; it does not retry.

## Running it

**PSoC:** build and flash `ece453-mtb-freertos-app`. In `main.c`, `DEMO_PI_ECHO`
must be commented out, otherwise the echo demo owns the UART pins and the
card task never starts. Console is 115200 8N1.

**Pi:** UART enabled in `raspi-config` with the serial console off, and
`pip install pyserial` inside the venv. Wiring is Pi TX to PSoC module-2 RX, Pi RX
to module-2 TX, and common GND (pins are set in `task_pi_uart.h`).

```
python run_yolo_cards.py --selftest   # logic check, no hardware
python run_yolo_cards.py --fake       # scripted hand, tests the UART link (no camera)
python run_yolo_cards.py              # live
```

Each send prints `(saw <card> at y=.../480, split=...)` first, which shows
which side of the line the card landed on.

## Status

Working and tested on hardware: Pi to PSoC UART link, card detection, one send per
physical card, P/D zone assignment, count staying in sync, hole-card flip
sequence (scripted hand), bot decisions printing. The game engine also has host
tests (`tests/test_blackjack.c`, `tests/test_owned.c`).

Not tested with real cards yet: the hole-card flip and dealer draws,
several rounds in a row, and clearing the table between rounds.

## What still needs to be built

These are gaps in what the repo contains today. The team should confirm
ownership of each.

- **Acting on decisions.** The bot only prints hit/stand/double/split. Nothing
  moves a card, a chip or an arm. The decision needs a hook (a function or queue
  the actuation code reads) instead of console text.
- **Physical bets.** Bet size is a number of units on the console; nothing places a
  bet.
- **Round control.** `bj new` and shuffling are manual. A trigger (button, timer,
  or "first card of a round starts it") is needed. This is a small PSoC change
  that needs a decision on the rules for when a round may start.
- **Other players and burn cards.** The engine models one player against the dealer
  only. Cards seen from other seats, or burned cards, would be rejected or
  miscounted.
- **Surrender and per-deck strategy tables.** Not implemented (see the blackjack README).
- **Camera layout.** The player/dealer split is a single line across the frame.
  Whoever fixes the camera mount should check the split and the "keep cards
  away from the line" rule in practice.

## Known limits of the card tracker

- Two identical cards within 400 px of each other (a split pair, for example) are
  treated as one card and the second is missed (`MERGE_PX` in the script).
- If the model reads the two corners of one card as different labels, the Pi sees
  two cards.
- Each frame takes ~520-650 ms on the Pi (the 640x640 model run dominates), so a
  card must stay put for ~1.6 s (`CONFIRM = 3`) to be accepted. Faster options:
  export the model at a smaller input size (320/416) or use a nano model.
- Cards near the zone line can flip between `P` and `D` when only one corner is
  detected.
- After a Pi reboot the engine's count is kept and the Pi re-syncs on the next
  card; do not send `reset` unless the shoe really was reshuffled.
