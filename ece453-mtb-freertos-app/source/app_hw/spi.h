/*
 *  Created on: Jan 18, 2022
 *      Author: Joe Krachey
 */

#ifndef SPI_H__
#define SPI_H__

#include "main.h"
#include "ece453_pins.h"

#define SPI_FREQ			1000000

/* LCD pin map (bit-banged, see spi_lcd_write). To move the LCD to another module
 * site, change only these five. CLK/DATA/CS are on the site's MOSI/MISO/CS_N
 * pins; DC and BLK are on its SCLK / ADC pins, not IO_0 / IO_1. */
#define LCD_PIN_CLK   MOD_0_PIN_SPI_MOSI
#define LCD_PIN_DATA  MOD_0_PIN_SPI_MISO
#define LCD_PIN_CS    MOD_0_PIN_SPI_CS_N
#define LCD_PIN_DC    P10_2
#define LCD_PIN_BLK   P10_4

/* Public Global Variables */
extern cyhal_spi_t mSPI;
extern SemaphoreHandle_t Semaphore_SPI;

cy_rslt_t spi_lcd_init(void);
void spi_lcd_write(uint8_t data);

/* Public API */
cy_rslt_t spi_init(module_site_t module_site);

#endif 
