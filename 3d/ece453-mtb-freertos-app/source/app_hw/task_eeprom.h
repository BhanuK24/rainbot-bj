/**
 * @file task_eeprom.h
 * @brief FreeRTOS hardware management task + CLI for the AT24C256C I2C EEPROM.
 *
 * CLI commands:
 *   eeprom_read  <4-digit hex addr>
 *   eeprom_write <4-digit hex addr> <2-digit hex value>
 *   eeprom_rc    show the blackjack running card count stored at
 *                EEPROM_ADDR_CARD_COUNT, and the address it was read from
 *
 * Inter-task communication (no global data is polled):
 *   CLI handler --[q_eeprom_req: eeprom_packet_t]--> task_eeprom
 *   CLI handler <--[q_eeprom_rsp: eeprom_packet_t]-- task_eeprom
 */
#ifndef __TASK_EEPROM_H__
#define __TASK_EEPROM_H__

#include "main.h"

typedef enum {
    EEPROM_OP_READ  = 0,
    EEPROM_OP_WRITE = 1,
} eeprom_op_t;

/** Message used for both requests and responses */
typedef struct {
    eeprom_op_t operation;
    uint16_t    address;
    uint8_t     value;    /**< write: data to write; response to read: data read */
    bool        success;  /**< set by task_eeprom in the response */
} eeprom_packet_t;

/** Where the running card count is mirrored: 2 bytes, little-endian int16.
 *  The 4-digit hex form matches the eeprom_read/eeprom_write commands. */
#define EEPROM_ADDR_CARD_COUNT 0x1111u

/** Blackjack settings + shoe snapshot (task_blackjack.c), 41 bytes inside one
 *  64-byte page (0x1140 is page-aligned). */
#define EEPROM_ADDR_SETTINGS 0x1140u

/** Write the running card count to EEPROM_ADDR_CARD_COUNT. Blocks ~5 ms for
 *  the write cycle; call from a task, never an ISR. */
cy_rslt_t eeprom_store_card_count(int16_t count);

/** Queue used to send requests to the EEPROM hardware task */
extern QueueHandle_t q_eeprom_req;
/** Queue used by the EEPROM hardware task to return results */
extern QueueHandle_t q_eeprom_rsp;

/**
 * @brief Create the queues, register the CLI commands and start the EEPROM
 *        hardware management task.
 *        Call after i2c_init() and before vTaskStartScheduler().
 */
void task_eeprom_init(void);

#endif /* __TASK_EEPROM_H__ */
