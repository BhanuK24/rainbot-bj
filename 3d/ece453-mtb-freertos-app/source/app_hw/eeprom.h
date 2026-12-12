/**
 * @file eeprom.h
 * @brief Driver for the Microchip AT24C256C 256Kbit (32KB) I2C EEPROM.
 *
 * Requires i2c_init() to have been called (uses i2c_master_obj and
 * Semaphore_I2C) and the FreeRTOS scheduler to be running.
 */
#ifndef __EEPROM_H__
#define __EEPROM_H__

#include <stdint.h>
#include <stdbool.h>
#include "i2c.h"

/* 7-bit I2C address: 0b1010 A2 A1 A0.  The datasheet's 0xA0/0xA1 are the
 * 8-bit forms (7-bit address << 1 | R/W); the HAL wants the 7-bit value.
 * Set to match how the A2/A1/A0 pins are wired (all GND = 0x50). */
#define EEPROM_A2 0
#define EEPROM_A1 0
#define EEPROM_A0 0
#define EEPROM_I2C_ADDR (0x50u | (EEPROM_A2 << 2) | (EEPROM_A1 << 1) | EEPROM_A0)

#define EEPROM_SIZE_BYTES 32768u
#define EEPROM_PAGE_SIZE 64u
#define EEPROM_WRITE_TIMEOUT_MS 10u /* tWR max is 5 ms */

/**
 * Read len bytes starting at mem_addr (sequential read).
 * @return CY_RSLT_SUCCESS or an I2C HAL error; CY_RSLT_TYPE_ERROR if the
 * range is out of bounds.
 */
cy_rslt_t eeprom_read(uint16_t mem_addr, uint8_t *data, uint16_t len);

/**
 * Write len bytes starting at mem_addr. Handles 64-byte page boundaries
 * and waits for each internal write cycle to complete before returning.
 */
cy_rslt_t eeprom_write(uint16_t mem_addr, const uint8_t *data, uint16_t len);

#endif /* __EEPROM_H__ */

