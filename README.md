# Rainbot: a blackjack-playing robot

Rainbot sits at a blackjack table as the player. A Raspberry Pi camera reads the
cards, and a PSoC 6 running FreeRTOS counts them (Hi-Lo), picks the bet and the
play (H17 basic strategy plus count deviations), then signals the play with
servos. The LCD and speaker show and announce what is going on.

```
 camera --> Raspberry Pi (YOLO) --UART--> PSoC 6 (count, strategy, bet) --> servos (hit/stand/double/split)
                                           ^                            --> LCD, audio, USB console
                                           |
                                    touch pads, IMU
```

## What it does

- **Sees cards.** A YOLO model on the Pi detects each new card and sends it once.
- **Plays the hand.** The PSoC tracks the running and true count, recommends a
  bet in units, and decides every player action. The order cards arrive in
  determines who gets them.
- **Acts.** Servos perform hit, stand, double and split.
- **Reports.** The LCD shows count, bet, hands, last decision, shoe left and the
  next card expected. Jingles play on win, loss and tie.
- **Watches the table.** The IMU raises a shake warning if the table is bumped.
- **Remembers.** The shoe and count are saved to EEPROM and restored at boot.

## Repo layout

| Path | What |
| --- | --- |
| `rainbot-pi/` | Pi client (`run_yolo_cards.py`) and card model (`models/playing_cards.onnx`) |
| `ece453-mtb-freertos-app/` | PSoC 6 firmware (ModusToolbox project) |
| `ece453-mtb-freertos-app/source/blackjack/` | Game engine and strategy, hardware independent ([rules and commands](ece453-mtb-freertos-app/source/blackjack/README.md)) |
| `ece453-mtb-freertos-app/source/app_hw/` | One FreeRTOS task or driver per peripheral |
| `ece453-mtb-freertos-app/tests/` | Host tests for the game engine |
| `3d/` | Enclosure and base plate models |

## Playing a round

1. **New shoe:** touch pad CS11 (also cancels any round in progress), type `r` + Enter on the Pi, or run `bj shuffle`
   on the PSoC console.
2. **Start the round:** touch pad CS7 or run `bj new`. This locks the bet from
   the current true count.
3. **Deal** in this order: player, dealer up card, player, dealer hole card
   (face down). Follow the "NEXT" prompt on the LCD.
4. **Play.** The bot decides and gestures; deal whatever it asks for next. Flip
   the hole card when prompted.
5. The result appears on the LCD. Clear the table and repeat from step 2.

## Running it

**PSoC:** build and flash `ece453-mtb-freertos-app` with ModusToolbox. The USB
console is 115200 8N1; `help` lists the commands. Leave `DEMO_PI_ECHO` in
`main.c` commented out, or the Pi link will not start.

**Pi:** enable the UART in `raspi-config` (serial console off) and install the
Python dependencies (`pyserial`, `opencv`, `numpy`, `onnxruntime`,
`picamera2`). Then, from `rainbot-pi/`:

```
python run_yolo_cards.py --selftest   # logic check, no hardware
python run_yolo_cards.py --fake       # scripted hand, tests the UART link
python run_yolo_cards.py              # live
```

While live: `r` reshuffles, `n` marks the table cleared, `q` quits.

**Wiring:**

| Part | Connection |
| --- | --- |
| Pi UART | Module site 2: Pi TX to P6_4, Pi RX to P6_5, common GND |
| LCD | Module site 0 |
| Touch (CAP1114), IMU (LSM6DSM), EEPROM, light sensor | Module site 1 I2C bus |
| Audio amplifier | DAC on P9_6 |
| Servos | P12_7, P12_6, P0_5; **separate 5 V supply**, GND shared with the PSoC |

The Pi to PSoC protocol is documented in
[task_pi_uart.h](ece453-mtb-freertos-app/source/app_hw/task_pi_uart.h).

## Limits

- Bets are only displayed; nothing places chips.
- One player against the dealer. Other seats and burn cards are not modeled.
- No surrender, and no per-deck-count strategy tables.
- Two identical cards close together in the frame can be read as one
  (`MERGE_PX` in `run_yolo_cards.py`).
- A card has to stay still for a few frames before it is accepted (`CONFIRM`).
