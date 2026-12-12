/*
 * ece453.c
 *
 *  Created on: Jan 18, 2022
 *      Author: Joe Krachey
 */

#include "spi.h"
#include "cy_result.h"
#include "cyhal_psoc6_01_116_bga_ble.h"
#include "ece453_pins.h"
#include "main.h"


cyhal_spi_t mSPI;
SemaphoreHandle_t Semaphore_SPI;


cy_rslt_t spi_lcd_init(void)
{
    cy_rslt_t result;

    // Initialize LCD clock pin
    result = cyhal_gpio_init(
        LCD_PIN_CLK,
        CYHAL_GPIO_DIR_OUTPUT,
        CYHAL_GPIO_DRIVE_STRONG,
        0
    );

    if (result != CY_RSLT_SUCCESS)
    {
        return result;
    }

    // Initialize LCD data pin
    result = cyhal_gpio_init(
        LCD_PIN_DATA,
        CYHAL_GPIO_DIR_OUTPUT,
        CYHAL_GPIO_DRIVE_STRONG,
        0
    );

    return result;
}

void spi_lcd_write(uint8_t data)
{
    /* Direct register writes: cyhal_gpio_write() is much slower and this runs
     * for every byte sent to the screen. */
    GPIO_PRT_Type *clk_port = CYHAL_GET_PORTADDR(LCD_PIN_CLK);
    GPIO_PRT_Type *data_port = CYHAL_GET_PORTADDR(LCD_PIN_DATA);

    // Send 8 bits, most significant bit first
    for (int i = 7; i >= 0; i--)
    {
        Cy_GPIO_Clr(clk_port, CYHAL_GET_PIN(LCD_PIN_CLK));
        Cy_GPIO_Write(data_port, CYHAL_GET_PIN(LCD_PIN_DATA), (data >> i) & 0x01);
        // Clock high: LCD samples data
        Cy_GPIO_Set(clk_port, CYHAL_GET_PIN(LCD_PIN_CLK));
    }

    // Return clock to idle low
    Cy_GPIO_Clr(clk_port, CYHAL_GET_PIN(LCD_PIN_CLK));
}


/* This function initializes the SPI interface for the specified module site */
/* It does NOT configure the Chip Select (CS) pin.  The CS pins should be */
/* configured separately a GPIO pin. */
cy_rslt_t spi_init(module_site_t module_site)
{
	cy_rslt_t   rslt;
	cyhal_gpio_t mosi = NC;
	cyhal_gpio_t miso = NC;
	cyhal_gpio_t sclk = NC;
	cyhal_gpio_t cs_n = NC;

	memset(&mSPI, 0, sizeof(mSPI));

	/* Set the pins for the SPI interface based on the module site */
	switch (module_site)
	{
		case MODULE_SITE_0:
		{
			mosi = MOD_0_PIN_SPI_MOSI;
			miso = MOD_0_PIN_SPI_MISO;
			sclk = MOD_0_PIN_SPI_SCLK;
			break;
		}
		case MODULE_SITE_1:
		{
			mosi = MOD_1_PIN_SPI_MOSI;
			miso = MOD_1_PIN_SPI_MISO;
			sclk = MOD_1_PIN_SPI_SCLK;
			break;
		}	
		default:
		{
			// Only Module Site 0 and Module Site 1 are valid for
			// SPI initialization

			/* Any return value that is not CY_RSLT_SUCCESS can be
			   used to indicate an error */
			return CY_RSLT_MODULE_DRIVER_SCB;
		}
	}

    // Configuring the  SPI master:  Specify the SPI interface pins, frame size, SPI Motorola mode
    // and master mode
    rslt = cyhal_spi_init(
    						&mSPI,
							mosi,			// MOSI Pin
							miso,			// MISO Pin
							sclk,			// Clock Pin
							cs_n, 	// CS -- Will control using an IO pin
							NULL,						// Clock Source -- if not provided a new clock will be allocated
							8,							// Bits per frame
							CYHAL_SPI_MODE_00_MSB,		// SPI Mode
							false						// Is Subordinate??
						);

    if (rslt == CY_RSLT_SUCCESS)
    {
        // Set the data rate
    	rslt = cyhal_spi_set_frequency(&mSPI, SPI_FREQ);

		if (rslt != CY_RSLT_SUCCESS)
		{
			return rslt;
		}
    }

	/* Create the semaphore used to grant mutual exclusion while using the SPI bus */
	Semaphore_SPI = xSemaphoreCreateMutex();

	if (Semaphore_SPI == NULL)
	{
		return CY_RSLT_MODULE_DRIVER_SCB;
	}

	return CY_RSLT_SUCCESS;

}


