#include "task_blackjack.h"
#include "task_console.h"
#include "task_lcd.h"
#include "task_eeprom.h"
#include "eeprom.h"
#include "i2c.h"
#include "task_servo.h"
#include "task_audio.h"
#include "task_pi_uart.h"
#include "../blackjack/blackjack.h"
#include "../blackjack/strategy.h"
#include <limits.h>
#include <string.h>

typedef enum {
    NEW, HIT, STAND, DOUBLE, SPLIT, CARD, CONFIG, SHUFFLE, STATUS, CANCEL,
    AUTO, DEVIATIONS, SPREAD, ADVICE, INSURANCE, RESET, WIN_SCREEN, LCD_RESET, SHAKE,
    CARD_OWNED /* keep last: the CLI maps command names by enum position */
} command_t;
typedef struct {
    command_t command;
    unsigned value, extra;
    uint16_t spread[BJ_BET_BUCKETS];
    QueueHandle_t reply; /* optional: receives the result (const char *, NULL = ok) */
} message_t;
static QueueHandle_t commands;
static QueueHandle_t replies;
static bj_game_t game; /* Owned exclusively by the blackjack task. */
static bool automatic = true;
static bool use_deviations = true;

BaseType_t blackjack_submit_card(uint8_t rank, TickType_t wait)
{
    message_t message = {.command = CARD, .value = rank};
    if (commands == NULL || rank < 1 || rank > 10) return pdFAIL;
    return xQueueSendToBack(commands, &message, wait);
}

BaseType_t blackjack_reset(void)
{
    message_t message = {.command = RESET};
    return commands ? xQueueSendToBack(commands, &message, 0) : pdFAIL;
}

BaseType_t blackjack_shake(void)
{
    message_t message = {.command = SHAKE};
    return commands ? xQueueSendToBack(commands, &message, 0) : pdFAIL;
}

BaseType_t blackjack_new_round(void)
{
    message_t message = {.command = NEW};
    return commands ? xQueueSendToBack(commands, &message, 0) : pdFAIL;
}

/* Send a command and wait for the task's verdict. Returns NULL if accepted.
 * ponytail: one shared reply queue, so only one task (task_pi_uart) may call
 * these; give each caller its own queue if a second one is ever added. */
static const char *request(message_t *message, TickType_t wait)
{
    const char *result = "Blackjack task not running.";
    if (commands == NULL || replies == NULL) return result;
    xQueueReset(replies); /* drop a stale reply left by an earlier timeout */
    message->reply = replies;
    if (xQueueSendToBack(commands, message, wait) != pdPASS) return "Blackjack queue full.";
    if (xQueueReceive(replies, &result, wait) != pdPASS) return "Blackjack task timed out.";
    return result;
}

const char *blackjack_card_ordered(uint8_t rank, TickType_t wait)
{
    message_t message = {.command = CARD_OWNED, .value = rank};
    return request(&message, wait);
}

const char *blackjack_shuffle(TickType_t wait)
{
    message_t message = {.command = SHUFFLE};
    return request(&message, wait);
}

int blackjack_running_count(void)
{
    return game.running_count; /* one aligned 16-bit read */
}

static char last_action[LCD_MSG_MAX_LENGTH] = "-"; /* bot's latest decision, shown on LCD line 2 */

/* LCD lines: 0 RC/TC, 1 bet, 2 hands, 3 last bot action, 4 shoe. Each line is
 * only sent when its text changes; if the LCD queue is full the cache stays
 * stale so the next command retries. */
#define BG_GOOD 0x0400 /* dark green: TC >= +2, bet up */
#define BG_BAD  0x8000 /* dark red: TC <= -1 */

static char shown[LCD_CONSOLE_MAX_LINES][LCD_MSG_MAX_LENGTH];
static uint16_t shown_bg = LCD_COLOR_WHITE; /* matches task_lcd's boot clear */
static bool shaken; /* warning stays on line 3 until new or shuffle is pressed */
#define NEXT_X 250 /* right-hand column on lines 0-1 */
static char shown_next[LCD_MSG_MAX_LENGTH];

/* What the game is waiting for; keep under ~11 characters to fit the column. */
static const char *next_step(void)
{
    static const char *const deal[] = {"PLAYER 1ST", "DEALER UP", "PLAYER 2ND", "HOLE CARD"};
    switch (game.phase)
    {
    case BJ_DEAL: return deal[game.deal_index];
    case BJ_PLAYER: return "YOUR MOVE";
    case BJ_PLAYER_CARD: return "HIT CARD";
    case BJ_DOUBLE_CARD: return "DOUBLE CARD";
    case BJ_SPLIT_CARD: return "SPLIT CARD";
    case BJ_DEALER: return "DEALER HIT";
    case BJ_REVEAL: return "FLIP HOLE";
    case BJ_INSURANCE: return "INSURANCE?";
    default: /* a round can end (bust) with the hole card still face down */
        return game.hole_unknown ? "FLIP HOLE" : bj_shuffle_due(&game) ? "SHUFFLE" : "PRESS NEW";
    }
}

/* Flash a banner over lines 2-3; the next lcd_show_info() redraws them. */
static void lcd_banner_color(const char *text, uint16_t flash)
{
    lcd_msg_t msg = {.command = LCD_CMD_WIN_ANIM, .bg = flash};
    if (xQueue_LCD == NULL) return;
    snprintf(msg.text, sizeof(msg.text), "%s", text);
    if (xQueueSendToBack(xQueue_LCD, &msg, 0) == pdPASS) shown[2][0] = shown[3][0] = '\0'; /* force redraw: banner spills into line 3 */
}

static void lcd_banner(const char *text) { lcd_banner_color(text, 0); }

/* half_units: net payout in half units, or 0 for no payout text (test). */
static void lcd_win_screen(int half_units)
{
    char text[LCD_MSG_MAX_LENGTH] = "*YOU WIN!*";
    if (half_units > 0)
        snprintf(text, sizeof(text), "*YOU WIN! +%d.%du*", half_units / 2, half_units % 2 * 5);
    lcd_banner(text);
}

#define BOOT_SCREEN_MS 2000u

static bool i2c_probe(uint8_t address, uint8_t reg, uint8_t *value, uint16_t length)
{
    xSemaphoreTake(Semaphore_I2C, portMAX_DELAY);
    cy_rslt_t result = cyhal_i2c_master_mem_read(&i2c_master_obj, address, reg, 1, value, length, 20);
    xSemaphoreGive(Semaphore_I2C);
    return result == CY_RSLT_SUCCESS;
}

/* Power-on self test: ask each I2C part to answer, show it for a moment. */
static void lcd_boot_screen(void)
{
    uint8_t v[2] = {0};
    bool cap = i2c_probe(0x28, 0xFD, v, 1) && v[0] == 0x3A; /* CAP1114 product ID */
    bool imu = i2c_probe(0x6A, 0x0F, v, 1) && v[0] == 0x6A; /* LSM6DSM WHO_AM_I */
    bool rom = eeprom_read(EEPROM_ADDR_SETTINGS, v, 1) == CY_RSLT_SUCCESS;
    /* LCD has no read-back: if this is readable, it works. */
    const struct { const char *name; bool ok; } part[] = {
        {"LCD", true}, {"CAP TOUCH", cap}, {"EEPROM", rom}, {"IMU", imu}};

    if (xQueue_LCD == NULL) return;
    for (uint8_t i = 0; i < 4; ++i)
    {
        const char *status = part[i].ok ? "OK" : "FAIL";
        lcd_msg_t msg = {.command = LCD_CMD_DRAW_STRING, .line = i, .x_offset = 4};
        snprintf(msg.text, sizeof(msg.text), "%s:", part[i].name);
        xQueueSendToBack(xQueue_LCD, &msg, pdMS_TO_TICKS(3000));
        msg.x_offset = 180; /* status column */
        msg.fg = part[i].ok ? 0x0400 /* dark green, readable on white */ : LCD_COLOR_RED;
        snprintf(msg.text, sizeof(msg.text), "%s", status);
        xQueueSendToBack(xQueue_LCD, &msg, pdMS_TO_TICKS(3000));
        task_print("Boot check %s: %s\r\n", part[i].name, status);
    }
    /* start the timer once the panel is up and drawing (bounded if it never is) */
    for (int i = 0; i < 300 && uxQueueMessagesWaiting(xQueue_LCD); ++i) vTaskDelay(pdMS_TO_TICKS(10));
    vTaskDelay(pdMS_TO_TICKS(BOOT_SCREEN_MS));
    lcd_msg_t clear = {.command = LCD_CMD_CLEAR_SCREEN, .bg = LCD_COLOR_WHITE};
    xQueueSendToBack(xQueue_LCD, &clear, pdMS_TO_TICKS(100));
}

static void lcd_show_info(void)
{
    char text[LCD_CONSOLE_MAX_LINES][LCD_MSG_MAX_LENGTH];
    int tc = bj_true_count_x100(&game);
    unsigned atc = (unsigned)(tc < 0 ? -tc : tc);
    unsigned bet = game.phase == BJ_IDLE || game.phase == BJ_DONE ? bj_next_bet(&game)
                                                                  : game.round_bet;

    if (xQueue_LCD == NULL) return;
    uint16_t bg = bj_cards_remaining(&game) == 0 ? LCD_COLOR_WHITE :
                  tc >= 200 ? BG_GOOD : tc <= -100 ? BG_BAD : LCD_COLOR_WHITE;
    if (bg != shown_bg)
    {
        lcd_msg_t clear = {.command = LCD_CMD_CLEAR_SCREEN, .bg = bg};
        if (xQueueSendToBack(xQueue_LCD, &clear, 0) != pdPASS) return;
        shown_bg = bg;
        memset(shown, 0, sizeof(shown)); /* clear wiped the text: redraw every line */
    }
    if (bj_cards_remaining(&game) == 0)
        snprintf(text[0], sizeof(text[0]), "RC:%+d TC:n/a", game.running_count);
    else
        snprintf(text[0], sizeof(text[0]), "RC:%+d TC:%s%u.%u", game.running_count,
                 tc < 0 ? "-" : "+", atc / 100, atc % 100 / 10);
    if (bet == 0) snprintf(text[1], sizeof(text[1]), "BET: SHUFFLE");
    else snprintf(text[1], sizeof(text[1]), "BET: %u unit%s", bet, bet == 1 ? "" : "s");
    if (game.phase == BJ_IDLE || game.hand_count == 0 || game.dealer.count == 0)
        snprintf(text[2], sizeof(text[2]), "HAND: -");
    else
    {
        static const char ranks[] = "?A23456789T";
        char dealer[BJ_MAX_CARDS + 1], player[BJ_MAX_CARDS + 1];
        const bj_hand_t *h = &game.hands[game.phase == BJ_DONE || game.active >= game.hand_count ? 0 : game.active];
        bool soft;
        unsigned n = game.hole_revealed ? game.dealer.count : 1; /* hide the hole card */
        for (unsigned i = 0; i < n; ++i) dealer[i] = ranks[game.dealer.cards[i]];
        dealer[n] = '\0';
        for (unsigned i = 0; i < h->count; ++i) player[i] = ranks[h->cards[i]];
        player[h->count] = '\0';
        unsigned total = bj_total(h, &soft);
        snprintf(text[2], sizeof(text[2]), "D:%s P:%s=%u%s", dealer, player, total, soft ? "s" : "");
    }
    snprintf(text[3], sizeof(text[3]), "BOT: %s", last_action);
    if (shaken) snprintf(text[3], sizeof(text[3]), "SHAKE! CHECK CARDS");
    if (bj_shuffle_due(&game)) snprintf(text[4], sizeof(text[4]), "SHOE: SHUFFLE DUE");
    else
    {
        unsigned left = bj_cards_remaining(&game) * 10u / 52u; /* tenths of a deck */
        snprintf(text[4], sizeof(text[4]), "SHOE: %u.%u decks", left / 10, left % 10);
    }

    for (uint8_t i = 0; i < LCD_CONSOLE_MAX_LINES; ++i)
    {
        lcd_msg_t msg = {.command = LCD_CMD_DRAW_STRING, .line = i, .x_offset = 4};
        const char *next = i == 1 ? next_step() : "";
        if (strcmp(text[i], shown[i]) == 0 && (i != 1 || strcmp(next, shown_next) == 0)) continue;
        memcpy(msg.text, text[i], sizeof(msg.text));
        if (xQueueSendToBack(xQueue_LCD, &msg, 0) != pdPASS) continue;
        if (i < 2) /* drawing the left side erased the whole line: redraw the right */
        {
            msg.x_offset = NEXT_X;
            msg.fg = bg == LCD_COLOR_WHITE ? LCD_COLOR_BLUE : LCD_COLOR_YELLOW;
            snprintf(msg.text, sizeof(msg.text), "%s", i == 0 ? "NEXT:" : next);
            if (xQueueSendToBack(xQueue_LCD, &msg, 0) != pdPASS) continue;
            if (i == 1) snprintf(shown_next, sizeof(shown_next), "%s", next);
        }
        memcpy(shown[i], text[i], sizeof(shown[i]));
    }
}

/* Settings blob: magic(2) decks pen spread[6] rc dealt remaining[1..10] sum.
 * Saved at round boundaries only (idle/done) and only when it changed, so a
 * power loss mid-round restores the last boundary. Restored shoe = same
 * semantics as `bj cancel`: consumed cards stay counted. */
#define SETTINGS_LEN 41u
#define SETTINGS_MAGIC0 0xB1u
#define SETTINGS_MAGIC1 0xAAu

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static unsigned get16(const uint8_t *p) { return (unsigned)(p[0] | (p[1] << 8)); }

static uint8_t settings_sum(const uint8_t *b)
{
    uint8_t sum = 0;
    for (unsigned i = 0; i < SETTINGS_LEN - 1; ++i) sum = (uint8_t)(sum + b[i]);
    return sum;
}

static void settings_pack(uint8_t *b)
{
    unsigned n = 0;
    b[n++] = SETTINGS_MAGIC0;
    b[n++] = SETTINGS_MAGIC1;
    b[n++] = game.decks;
    b[n++] = game.penetration;
    for (unsigned i = 0; i < BJ_BET_BUCKETS; ++i, n += 2) put16(b + n, game.spread[i]);
    put16(b + n, (uint16_t)game.running_count); n += 2;
    put16(b + n, game.dealt); n += 2;
    for (unsigned r = 1; r <= 10; ++r, n += 2) put16(b + n, game.remaining[r]);
    b[n] = settings_sum(b);
}

/* Validates everything (corrupt/blank EEPROM must never produce a bad shoe). */
static bool settings_apply(const uint8_t *b)
{
    uint16_t spread[BJ_BET_BUCKETS], remaining[11] = {0};
    unsigned n = 4, total = 0, decks = b[2], dealt;
    int16_t rc;

    if (b[0] != SETTINGS_MAGIC0 || b[1] != SETTINGS_MAGIC1 || b[SETTINGS_LEN - 1] != settings_sum(b))
        return false;
    for (unsigned i = 0; i < BJ_BET_BUCKETS; ++i, n += 2) spread[i] = (uint16_t)get16(b + n);
    rc = (int16_t)get16(b + n); n += 2;
    dealt = get16(b + n); n += 2;
    for (unsigned r = 1; r <= 10; ++r, n += 2)
    {
        remaining[r] = (uint16_t)get16(b + n);
        if (remaining[r] > decks * (r == 10 ? 16u : 4u)) return false;
        total += remaining[r];
    }
    if (total + dealt != decks * 52u) return false;
    if (!bj_configure(&game, decks, b[3]) || !bj_set_spread(&game, spread))
    {
        bj_init(&game); /* partly applied: back to defaults */
        return false;
    }
    memcpy(game.remaining, remaining, sizeof(remaining));
    game.dealt = (uint16_t)dealt;
    game.running_count = rc;
    return true;
}

static void settings_load(void)
{
    uint8_t b[SETTINGS_LEN];
    if (eeprom_read(EEPROM_ADDR_SETTINGS, b, sizeof(b)) == CY_RSLT_SUCCESS && settings_apply(b))
        task_print("Restored from EEPROM: %u decks, cut %u%%, RC %d, dealt %u.\r\n",
                   game.decks, game.penetration, game.running_count, game.dealt);
}

static void settings_save(void)
{
    static uint8_t saved[SETTINGS_LEN];
    uint8_t b[SETTINGS_LEN];

    if (game.phase != BJ_IDLE && game.phase != BJ_DONE) return;
    settings_pack(b);
    if (memcmp(b, saved, sizeof(b)) == 0) return;
    if (eeprom_write(EEPROM_ADDR_SETTINGS, b, sizeof(b)) == CY_RSLT_SUCCESS) memcpy(saved, b, sizeof(b));
    else task_print_warning("EEPROM: could not save settings");
}

/* Mirror the running count into EEPROM (address EEPROM_ADDR_CARD_COUNT)
 * whenever it changes. A failed write is retried on the next command. */
static void eeprom_save_count(void)
{
    static int saved = INT_MIN;
    int rc = blackjack_running_count();

    if (rc == saved) return;
    if (eeprom_store_card_count((int16_t)rc) == CY_RSLT_SUCCESS) saved = rc;
    else task_print_warning("EEPROM: could not save card count");
}

static void print_hand(const bj_hand_t *h, unsigned index, bool dealer, bool hidden)
{
    char cards[BJ_MAX_CARDS * 2 + 1];
    static const char ranks[] = "?A23456789T";
    static const char *const results[] = {"", "loss", "push", "win", "blackjack"};
    unsigned offset = 0;
    for (unsigned i = 0; i < h->count; ++i)
    {
        cards[offset++] = hidden && i == 1 ? '?' : ranks[h->cards[i]];
        cards[offset++] = ' ';
    }
    cards[offset] = '\0';
    if (hidden)
        task_print("Dealer: %s(total hidden)\r\n", cards);
    else
    {
        bool soft;
        unsigned value = bj_total(h, &soft);
        if (dealer)
            task_print("Dealer: %s= %u%s\r\n", cards, value, soft ? " soft" : "");
        else
            task_print("Hand %u: %s= %u%s x%u %s\r\n", index + 1,
                       cards, value, soft ? "s" : "", h->wager, results[h->result]);
    }
}

static void status(void)
{
    int tc = bj_true_count_x100(&game);
    unsigned absolute = (unsigned)(tc < 0 ? -tc : tc);
    task_print("H17 | %u decks | cut %u%% | dealt %u/%u%s\r\n", game.decks,
               game.penetration, game.dealt, game.decks * 52u,
               bj_shuffle_due(&game) ? " | SHUFFLE DUE" : "");
    task_print("Bot %s | deviations %s | profile BJA H17 shoe\r\n",
               automatic ? "on" : "off", use_deviations ? "on" : "off");
    task_print("Bet ramp TC<=0/1/2/3/4/5+: %u/%u/%u/%u/%u/%u units\r\n",
               game.spread[0], game.spread[1], game.spread[2], game.spread[3],
               game.spread[4], game.spread[5]);
    if (bj_cards_remaining(&game) == 0)
        task_print("Hi-Lo RC=%d TC=n/a | remaining=0\r\n", game.running_count);
    else
        task_print("Hi-Lo RC=%d TC=%s%u.%02u | remaining=%u\r\n", game.running_count,
                   tc < 0 ? "-" : "", absolute / 100, absolute % 100,
                   bj_cards_remaining(&game));
    if (game.phase != BJ_IDLE)
    {
        task_print("Locked initial bet: %u units at TC %d\r\n",
                   game.round_bet, game.round_bet_true_count);
        if (game.insurance_half_units)
            task_print("Insurance: %u.%u units\r\n", game.insurance_half_units / 2,
                       (game.insurance_half_units % 2) * 5);
        for (unsigned i = 0; i < game.hand_count; ++i)
            print_hand(&game.hands[i], i, false, false);
        print_hand(&game.dealer, 0, true, !game.hole_revealed);
        if (game.phase == BJ_DONE)
        {
            int net = game.payout_half_units;
            unsigned magnitude = (unsigned)(net < 0 ? -net : net);
            task_print("Round net: %s%u.%u units\r\n", net < 0 ? "-" : "+",
                       magnitude / 2, (magnitude % 2) * 5);
        }
        else if (game.phase != BJ_DEAL && game.phase != BJ_DEALER &&
                 game.phase != BJ_REVEAL)
            task_print("Active hand: %u\r\n", game.active + 1);
    }
    if (game.phase == BJ_IDLE || game.phase == BJ_DONE)
        task_print("Next initial bet: %u units%s\r\n", bj_next_bet(&game),
                   bj_next_bet(&game) == 0 ? " (shuffle required)" : "");
    task_print("%s\r\n", bj_prompt(&game));
}

static void print_decision(bj_decision_t decision)
{
    task_print("Bot: %s [%s] %s\r\n", bj_bot_action_name(decision.action),
               decision.deviation ? "index" : "basic", decision.reason);
    snprintf(last_action, sizeof(last_action), "%s%s", bj_bot_action_name(decision.action),
             decision.deviation ? " (index)" : "");
}

/* Act out an accepted player decision.  Insurance has no gesture. */
static void gesture(bj_bot_action_t action)
{
    switch (action)
    {
    case BJ_BOT_HIT: servo_gesture(SERVO_GESTURE_HIT); break;
    case BJ_BOT_STAND: servo_gesture(SERVO_GESTURE_STAND); break;
    case BJ_BOT_DOUBLE: servo_gesture(SERVO_GESTURE_DOUBLE); break;
    case BJ_BOT_SPLIT: servo_gesture(SERVO_GESTURE_SPLIT); break;
    default: break;
    }
}

static void run_bot(void)
{
    /* Actions can advance through stood/split hands without requiring a card.
     * Stop as soon as the engine requests input or finishes the round. */
    while (automatic && (game.phase == BJ_PLAYER || game.phase == BJ_INSURANCE))
    {
        bj_decision_t decision = bj_decide(&game, use_deviations);
        print_decision(decision);
        const char *error_text = bj_apply_decision(&game, decision);
        if (error_text)
        {
            task_print("Bot error: %s\r\n", error_text);
            break;
        }
        gesture(decision.action);
    }
}

static void blackjack_task(void *arg)
{
    message_t message;
    (void)arg;
    settings_load(); /* before the first screen/count mirror so they show restored state */
    lcd_boot_screen();
    lcd_show_info(); /* initial screen; the LCD queue holds it until the panel is ready */
    eeprom_save_count(); /* mirror the (possibly restored) count */
    for (;;)
    {
        if (xQueueReceive(commands, &message, portMAX_DELAY) != pdPASS) continue;
        if (message.command == LCD_RESET) /* screen only: the game is untouched */
        {
            lcd_msg_t reset = {.command = LCD_CMD_RESET};
            if (xQueue_LCD && xQueueSendToBack(xQueue_LCD, &reset, pdMS_TO_TICKS(100)) == pdPASS)
            {
                shown_bg = LCD_COLOR_WHITE;
                memset(shown, 0, sizeof(shown)); /* redraw every line */
                lcd_show_info();
            }
            continue;
        }
        if (message.command == SHAKE) /* warning only: the game is untouched */
        {
            shaken = true;
            lcd_banner("*SHAKE DETECTED*");
            audio_play_jingle(AUDIO_CMD_ALERT);
            lcd_show_info();
            continue;
        }
        const char *error_text = NULL;
        const bj_phase_t phase_before = game.phase;
        switch (message.command)
        {
        case NEW:
            if (shaken)
            {
                shaken = false;
                /* mid-round, this press only dismisses the warning */
                if (game.phase != BJ_IDLE && game.phase != BJ_DONE) break;
            }
            error_text = bj_start(&game);
            strcpy(last_action, "-");
            /* say why on screen when refused, not just on the console */
            lcd_banner(!error_text ? "*NEW ROUND*" :
                       game.phase != BJ_IDLE && game.phase != BJ_DONE ? "*ROUND ACTIVE*" :
                       game.hole_unknown ? "*FLIP HOLE CARD*" : "*SHUFFLE FIRST*");
            break;
        case HIT: error_text = bj_action(&game, "hit"); if (!error_text) gesture(BJ_BOT_HIT); break;
        case STAND: error_text = bj_action(&game, "stand"); if (!error_text) gesture(BJ_BOT_STAND); break;
        case DOUBLE: error_text = bj_action(&game, "double"); if (!error_text) gesture(BJ_BOT_DOUBLE); break;
        case SPLIT: error_text = bj_action(&game, "split"); if (!error_text) gesture(BJ_BOT_SPLIT); break;
        case CARD: error_text = bj_card(&game, message.value); break;
        case CONFIG:
            if (!bj_configure(&game, message.value, message.extra))
                error_text = "Config needs an inactive round, decks 1..8, penetration 1..100.";
            break;
        case SHUFFLE:
            shaken = false;
            if (!bj_shuffle(&game)) error_text = "Finish or cancel the round before shuffling.";
            else { pi_uart_notify_shuffle(); lcd_banner("*SHUFFLED*"); }
            break;
        case CANCEL: bj_cancel(&game); task_print("Round cancelled; no settlement.\r\n"); break;
        case RESET: /* cancel any round, then new shoe: count and inventory back to 0 */
            shaken = false;
            bj_cancel(&game);
            bj_shuffle(&game);
            pi_uart_notify_shuffle();
            lcd_banner("*SHUFFLED*");
            strcpy(last_action, "-");
            task_print("Game reset: new shoe, count 0.\r\n");
            break;
        case STATUS: break;
        case WIN_SCREEN: lcd_win_screen(0); break; /* test trigger */
        case AUTO: automatic = message.value != 0; break;
        case DEVIATIONS: use_deviations = message.value != 0; break;
        case SPREAD:
            if (!bj_set_spread(&game, message.spread))
                error_text = "Spread needs an inactive round and six nondecreasing values in 1..100.";
            break;
        case ADVICE: print_decision(bj_decide(&game, use_deviations)); break;
        case INSURANCE: error_text = bj_insurance(&game, message.value != 0); break;
        case CARD_OWNED:
            error_text = bj_card_ordered(&game, message.value);
            break;
        default: error_text = "Invalid blackjack command."; break;
        }
        if (message.reply) xQueueSendToBack(message.reply, &error_text, 0);
        if (error_text) task_print("%s\r\n", error_text);
        if (!error_text) run_bot();
        if (game.phase == BJ_DONE && phase_before != BJ_DONE)
        {
            /* Judged on the round's net payout */
            if (game.payout_half_units > 0)
            {
                lcd_win_screen(game.payout_half_units);
                audio_play_jingle(AUDIO_CMD_WIN);
            }
            else if (game.payout_half_units < 0)
            {
                unsigned lost = (unsigned)-game.payout_half_units;
                char text[LCD_MSG_MAX_LENGTH];
                snprintf(text, sizeof(text), "*YOU LOSE -%u.%u*", lost / 2, lost % 2 * 5);
                lcd_banner_color(text, LCD_COLOR_RED);
                audio_play_jingle(AUDIO_CMD_LOSE);
            }
            else
            {
                lcd_banner("*PUSH - TIE*");
                audio_play_jingle(AUDIO_CMD_TIE);
            }
        }
        status();
        lcd_show_info();
        eeprom_save_count();
        settings_save();
    }
}

static bool equals(const char *p, BaseType_t n, const char *word)
{
    return p && n == (BaseType_t)strlen(word) && strncmp(p, word, (size_t)n) == 0;
}

static bool number(const char *p, BaseType_t n, unsigned *value)
{
    *value = 0;
    if (!p || n == 0) return false;
    for (BaseType_t i = 0; i < n; ++i)
    {
        if (p[i] < '0' || p[i] > '9' || *value > 100) return false;
        *value = *value * 10 + (unsigned)(p[i] - '0');
    }
    return *value <= 100;
}

static BaseType_t cli(char *buffer, size_t length, const char *command)
{
    BaseType_t sizes[8] = {0};
    const char *parameters[8];
    for (unsigned i = 0; i < 8; ++i)
        parameters[i] = FreeRTOS_CLIGetParameter(command, (UBaseType_t)(i + 1), &sizes[i]);
    const char *p1 = parameters[0], *p2 = parameters[1], *p3 = parameters[2];
    BaseType_t n1 = sizes[0], n2 = sizes[1], n3 = sizes[2];
    message_t message = {.command = STATUS};
    if (parameters[7]) goto invalid;
    if (equals(p1, n1, "spread"))
    {
        message.command = SPREAD;
        unsigned value;
        for (unsigned i = 0; i < BJ_BET_BUCKETS; ++i)
        {
            if (!number(parameters[i + 1], sizes[i + 1], &value) || value < 1 ||
                (i > 0 && value < message.spread[i - 1])) goto invalid;
            message.spread[i] = (uint16_t)value;
        }
    }
    else if (parameters[3]) goto invalid;
    else if (equals(p1, n1, "config"))
    {
        message.command = CONFIG;
        if (!number(p2, n2, &message.value) || !number(p3, n3, &message.extra) ||
            message.value < 1 || message.value > 8 || message.extra < 1) goto invalid;
    }
    else if (equals(p1, n1, "auto") || equals(p1, n1, "deviations") ||
             equals(p1, n1, "insurance"))
    {
        bool insurance = equals(p1, n1, "insurance");
        message.command = insurance ? INSURANCE :
            (equals(p1, n1, "auto") ? AUTO : DEVIATIONS);
        if (p3) goto invalid;
        if (equals(p2, n2, insurance ? "yes" : "on")) message.value = 1;
        else if (!equals(p2, n2, insurance ? "no" : "off")) goto invalid;
    }
    else if (equals(p1, n1, "advice") && !p2) message.command = ADVICE;
    else if (equals(p1, n1, "win_screen") && !p2) message.command = WIN_SCREEN;
    else if (equals(p1, n1, "card"))
    {
        message.command = CARD;
        if (p3 || !p2) goto invalid;
        if (n2 == 1 && strchr("AaTtJjQqKk", p2[0]))
            message.value = p2[0] == 'A' || p2[0] == 'a' ? 1 : 10;
        else if (!number(p2, n2, &message.value) || message.value < 1 || message.value > 10)
            goto invalid;
    }
    else
    {
        static const char *const names[] = {
            "new", "hit", "stand", "double", "split", "", "", "shuffle", "status", "cancel"
        };
        if (p2) goto invalid;
        bool found = p1 == NULL;
        for (unsigned i = 0; i < sizeof(names) / sizeof(names[0]); ++i)
            if (names[i][0] && equals(p1, n1, names[i]))
            { message.command = (command_t)i; found = true; break; }
        if (!found) goto invalid;
    }
    snprintf(buffer, length, "%s\r\n",
             xQueueSendToBack(commands, &message, 0) == pdPASS
                 ? "Blackjack command queued." : "Blackjack queue full; retry.");
    return pdFALSE;
invalid:
    snprintf(buffer, length, "Usage: bj new|hit|stand|double|split|status|shuffle|cancel\r\n"
             "bj card <A|2..10|T|J|Q|K> | bj config <decks 1..8> <penetration 1..100>\r\n"
             "bj auto on|off | bj deviations on|off | bj advice | bj insurance yes|no | bj win_screen\r\n"
             "bj spread <TC<=0> <TC1> <TC2> <TC3> <TC4> <TC5+> (units 1..100, nondecreasing)\r\n");
    return pdFALSE;
}

static BaseType_t cli_lcd(char *buffer, size_t length, const char *command)
{
    BaseType_t n = 0;
    const char *p = FreeRTOS_CLIGetParameter(command, 1, &n);
    message_t message = {.command = LCD_RESET};

    if (!equals(p, n, "reset"))
        snprintf(buffer, length, "Usage: lcd reset\r\n");
    else
        snprintf(buffer, length, "%s\r\n",
                 xQueueSendToBack(commands, &message, 0) == pdPASS
                     ? "LCD reset queued." : "Blackjack queue full; retry.");
    return pdFALSE;
}

static const CLI_Command_Definition_t lcd_definition = {
    "lcd", "\r\nlcd reset\r\n   Restart the screen and redraw it\r\n", cli_lcd, -1
};

static const CLI_Command_Definition_t definition = {
    "bj", "\r\nbj new|hit|stand|double|split|status|shuffle|cancel\r\n"
    "bj card <A|2..10|T|J|Q|K> (placeholder input)\r\n"
    "bj config <decks 1..8> <penetration percent 1..100>\r\n"
    "bj auto on|off | bj deviations on|off | bj advice | bj insurance yes|no | bj win_screen\r\n"
    "bj spread <TC<=0> <TC1> <TC2> <TC3> <TC4> <TC5+> (units 1..100, nondecreasing)\r\n", cli, -1
};

void task_blackjack_init(void)
{
    bj_init(&game);
    commands = xQueueCreate(16, sizeof(message_t));
    replies = xQueueCreate(1, sizeof(const char *));
    configASSERT(commands != NULL && replies != NULL);
    /* configMAX_PRIORITIES is 7, so "- 7" was priority 0 (idle). Match the other tasks. */
    BaseType_t result = xTaskCreate(blackjack_task, "Blackjack",
        5 * configMINIMAL_STACK_SIZE, NULL, configMAX_PRIORITIES - 6, NULL);
    configASSERT(result == pdPASS);
    result = FreeRTOS_CLIRegisterCommand(&definition);
    configASSERT(result == pdPASS);
    result = FreeRTOS_CLIRegisterCommand(&lcd_definition);
    configASSERT(result == pdPASS);
    (void)result;
}
