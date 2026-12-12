/**
 * @file veml6030.c
 * @brief VEML6030 ambient light sensor driver (shared I2C bus).
 * Called from task_veml6030; no CLI or task code here.
 *
 * Registers are 16-bit, little-endian (LSB first on the wire).
 */
#include "veml6030.h"
#include "i2c.h"

#define VEML_REG_CONFIG     (0x00u)
#define VEML_REG_ALS        (0x04u)
#define VEML_REG_WHITE      (0x05u)

/* Config: ALS_GAIN=00 (x1), ALS_IT=0000 (100 ms), ALS_SD=0 (power on) */
#define VEML_CONFIG_VALUE   (0x0000u)

/* Resolution at gain x1, IT 100 ms = 0.0672 lux/count (datasheet table) */
#define VEML_LUX_PER_COUNT  (0.0672f)

#define VEML_XFER_TIMEOUT_MS (50u)
#define VEML_IT_WAIT_MS      (125u)   /* > 100 ms integration time */

static bool veml_configured = false;

/* Caller must hold Semaphore_I2C */
static cy_rslt_t veml_write_reg(uint8_t reg, uint16_t val)
{
    uint8_t buf[3] = { reg, (uint8_t)(val & 0xFF), (uint8_t)(val >> 8) };
    return cyhal_i2c_master_write(&i2c_master_obj, VEML6030_I2C_ADDR,
                                  buf, sizeof(buf), VEML_XFER_TIMEOUT_MS, true);
}

/* Caller must hold Semaphore_I2C */
static cy_rslt_t veml_read_reg(uint8_t reg, uint16_t *val)
{
    uint8_t rx[2];
    /* No stop after the command byte => repeated start */
    cy_rslt_t rslt = cyhal_i2c_master_write(&i2c_master_obj, VEML6030_I2C_ADDR,
                                            &reg, 1, VEML_XFER_TIMEOUT_MS, false);
    if (rslt == CY_RSLT_SUCCESS)
    {
        rslt = cyhal_i2c_master_read(&i2c_master_obj, VEML6030_I2C_ADDR,
                                     rx, 2, VEML_XFER_TIMEOUT_MS, true);
    }
    if (rslt == CY_RSLT_SUCCESS)
    {
        *val = (uint16_t)(rx[0] | (rx[1] << 8));
    }
    return rslt;
}

cy_rslt_t veml6030_init(void)
{
    xSemaphoreTake(Semaphore_I2C, portMAX_DELAY);
    cy_rslt_t rslt = veml_write_reg(VEML_REG_CONFIG, VEML_CONFIG_VALUE);
    xSemaphoreGive(Semaphore_I2C);

    if (rslt == CY_RSLT_SUCCESS)
    {
        veml_configured = true;
        vTaskDelay(pdMS_TO_TICKS(VEML_IT_WAIT_MS)); /* first sample */
    }
    return rslt;
}

cy_rslt_t veml6030_read_lux(float *lux)
{
    if (!veml_configured)
    {
        cy_rslt_t r = veml6030_init();
        if (r != CY_RSLT_SUCCESS) return r;
    }

    uint16_t counts = 0;
    xSemaphoreTake(Semaphore_I2C, portMAX_DELAY);
    cy_rslt_t rslt = veml_read_reg(VEML_REG_ALS, &counts);
    xSemaphoreGive(Semaphore_I2C);
    if (rslt != CY_RSLT_SUCCESS) return rslt;

    float x = (float)counts * VEML_LUX_PER_COUNT;

    /* Datasheet nonlinearity correction (needed above ~1000 lux) */
    if (x > 1000.0f)
    {
        x = (((6.0135e-13f * x - 9.3924e-9f) * x + 8.1488e-5f) * x + 1.0023f) * x;
    }
    *lux = x;
    return CY_RSLT_SUCCESS;
}
