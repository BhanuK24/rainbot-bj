/**
 * @file eeprom.c
 * @brief Driver for the Microchip AT24C256C I2C EEPROM.
 */
#include "eeprom.h"

#define I2C_XFER_TIMEOUT_MS 50u

/**
 * Poll the device until it ACKs its address (internal write finished).
 * Caller must hold Semaphore_I2C.
 */
static cy_rslt_t eeprom_wait_ready(uint16_t mem_addr)
{
	uint8_t addr_buf[2] = {(uint8_t)(mem_addr >> 8), (uint8_t)(mem_addr & 0xFF)};
	cy_rslt_t rslt = CY_RSLT_TYPE_ERROR;

	for (uint32_t i = 0; i < EEPROM_WRITE_TIMEOUT_MS; i++)
	{
		/* Device NACKs while busy; ACK means the write cycle is done */
		rslt = cyhal_i2c_master_write(&i2c_master_obj, EEPROM_I2C_ADDR,
									  addr_buf, 2, I2C_XFER_TIMEOUT_MS, true);
		if (rslt == CY_RSLT_SUCCESS)
		{
			return rslt;
		}
		vTaskDelay(pdMS_TO_TICKS(1));
	}
	return rslt;
}

cy_rslt_t eeprom_read(uint16_t mem_addr, uint8_t *data, uint16_t len)
{
	cy_rslt_t rslt;
	uint8_t addr_buf[2] = {(uint8_t)(mem_addr >> 8), (uint8_t)(mem_addr & 0xFF)};

	if (data == NULL || len == 0 || ((uint32_t)mem_addr + len) > EEPROM_SIZE_BYTES)
	{
		return CY_RSLT_TYPE_ERROR;
	}

	xSemaphoreTake(Semaphore_I2C, portMAX_DELAY);

	/* Set the internal address pointer (no stop => repeated start) */
	rslt = cyhal_i2c_master_write(&i2c_master_obj, EEPROM_I2C_ADDR,
								  addr_buf, 2, I2C_XFER_TIMEOUT_MS, false);
	if (rslt == CY_RSLT_SUCCESS)
	{
		rslt = cyhal_i2c_master_read(&i2c_master_obj, EEPROM_I2C_ADDR,
									 data, len, I2C_XFER_TIMEOUT_MS, true);
	}

	xSemaphoreGive(Semaphore_I2C);
	return rslt;
}

cy_rslt_t eeprom_write(uint16_t mem_addr, const uint8_t *data, uint16_t len)
{
	cy_rslt_t rslt = CY_RSLT_SUCCESS;
	uint8_t buf[2 + EEPROM_PAGE_SIZE];

	if (data == NULL || len == 0 || ((uint32_t)mem_addr + len) > EEPROM_SIZE_BYTES)
	{
		return CY_RSLT_TYPE_ERROR;
	}

	while (len > 0)
	{
		/* Never cross a page boundary: the address would wrap in-page */
		uint16_t room = EEPROM_PAGE_SIZE - (mem_addr % EEPROM_PAGE_SIZE);
		uint16_t chunk = (len < room) ? len : room;

		buf[0] = (uint8_t)(mem_addr >> 8);
		buf[1] = (uint8_t)(mem_addr & 0xFF);
		memcpy(&buf[2], data, chunk);

		xSemaphoreTake(Semaphore_I2C, portMAX_DELAY);

		rslt = cyhal_i2c_master_write(&i2c_master_obj, EEPROM_I2C_ADDR,
									  buf, chunk + 2, I2C_XFER_TIMEOUT_MS, true);
		if (rslt == CY_RSLT_SUCCESS)
		{
			/* Wait for the ~5 ms internal write cycle (ACK polling) */
			rslt = eeprom_wait_ready(mem_addr);
		}

		xSemaphoreGive(Semaphore_I2C);

		if (rslt != CY_RSLT_SUCCESS)
		{
			return rslt;
		}

		mem_addr += chunk;
		data += chunk;
		len -= chunk;
	}

	return rslt;
}

