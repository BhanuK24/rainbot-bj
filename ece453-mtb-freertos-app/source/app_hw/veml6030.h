/**
 * @file veml6030.h
 * @brief Low-level driver for the VEML6030 ambient light sensor.
 *
 * Uses the shared I2C bus (Semaphore_I2C). Requires i2c_init() first.
 */
#ifndef __VEML6030_H__
#define __VEML6030_H__

#include "main.h"

/** 7-bit address: 0x10 when ADDR pin = GND, 0x48 when ADDR pin = VDD */
#define VEML6030_I2C_ADDR   (0x10u)

/** Write config (gain x1, 100 ms integration, power on). */
cy_rslt_t veml6030_init(void);

/** Read ALS counts and convert to lux. */
cy_rslt_t veml6030_read_lux(float *lux);

#endif /* __VEML6030_H__ */

