#include "lcd.h"
#include "spi.h"

extern cyhal_spi_t mSPI;
extern SemaphoreHandle_t Semaphore_SPI;

/******************************************************************************
 * Begin LCD communication
 ******************************************************************************/
static void lcd_begin(void)
{
    cyhal_gpio_write(LCD_PIN_CS, 0);
}

/******************************************************************************
 * End LCD communication
 ******************************************************************************/
static void lcd_end(void)
{
    cyhal_gpio_write(LCD_PIN_CS, 1);
}

/******************************************************************************
 * Write command while LCD is selected
 ******************************************************************************/
static void lcd_write_cmd_u8(uint8_t cmd)
{
    cyhal_gpio_write(LCD_PIN_DC, 0);
    spi_lcd_write(cmd);
}

/******************************************************************************
 * Write data while LCD is selected
 ******************************************************************************/
static void lcd_write_data_u8(uint8_t data)
{
    cyhal_gpio_write(LCD_PIN_DC, 1);
    spi_lcd_write(data);
}

/******************************************************************************
 * Write 16-bit data while LCD is selected
 ******************************************************************************/
static void lcd_write_data_u16(uint16_t data)
{
    lcd_write_data_u8((uint8_t)(data >> 8));
    lcd_write_data_u8((uint8_t)(data & 0xFF));
}


static void lcd_get_coordinates(
    uint16_t x_start,
    uint16_t y_start,
    uint16_t width_pixels,
    uint16_t height_pixels,
    uint16_t *x0,
    uint16_t *x1,
    uint16_t *y0,
    uint16_t *y1,
    bool centered)
{
    if (centered)
    {
        *x0 = x_start - width_pixels / 2;
        *y0 = y_start - height_pixels / 2;
    }
    else
    {
        *x0 = x_start;
        *y0 = y_start;
    }

    *x1 = *x0 + width_pixels - 1;
    *y1 = *y0 + height_pixels - 1;
}


/*******************************************************************************
* Function Name: lcd_clear_screen
********************************************************************************
* Summary: clears the entire screen with the provided color.
*
* Return:
*  Nothing
*******************************************************************************/
void lcd_clear_screen(uint16_t color)
{
    lcd_set_pos(0, LCD_COLS - 1, 0, LCD_ROWS - 1);

    for (uint32_t i = 0; i < (uint32_t)LCD_COLS * LCD_ROWS; i++)
    {
        lcd_write_data_u16(color);
    }

    lcd_end();
}

/*******************************************************************************
* Function Name: lcd_set_pos
********************************************************************************
* Summary: Sets the boundaries of the active portion of the screen.  When data
*          is written to the LCD, it will be written at addr of x0,y0.
*
* Return:
*  Nothing
*******************************************************************************/
void lcd_set_pos(uint16_t x0, uint16_t x1,
                 uint16_t y0, uint16_t y1)
{
    // MV swaps axes, so the short-axis offset applies to y: 14 with MY (12 if not flipped)
    y0 += 14;
    y1 += 14;

    lcd_begin();

    lcd_write_cmd_u8(LCD_CMD_SET_COLUMN_ADDR);
    lcd_write_data_u16(x0);
    lcd_write_data_u16(x1);

    lcd_write_cmd_u8(LCD_CMD_SET_PAGE_ADDR);
    lcd_write_data_u16(y0);
    lcd_write_data_u16(y1);

    lcd_write_cmd_u8(LCD_CMD_MEMORY_WRITE);

    //lcd_end();
}

/*******************************************************************************
* Function Name: lcd_draw_rectangle
********************************************************************************
* Summary: Draws a rectangle starting at x_start,y_start.
* Returns:
*  Nothing
*******************************************************************************/
void lcd_draw_rectangle
  (
  uint16_t x_start,                 // X coordinate starting address
  uint16_t y_start,                 // Y coordinate starting address
  uint16_t width_pixels,            // image width
  uint16_t height_pixels,           // image height
  uint16_t fColor,                  // foreground color
  bool centered                     // Center the image on the provided coordinates
)
{
  uint16_t i;
  uint16_t j;
  uint16_t x0;
  uint16_t x1;
  uint16_t y0;
  uint16_t y1;

  lcd_get_coordinates(
    x_start, 
    y_start, 
    width_pixels, 
    height_pixels, 
    &x0, 
    &x1, 
    &y0, 
    &y1,
    centered
  ); 

  lcd_set_pos(x0,x1, y0, y1);

  for (i=0;i< height_pixels ;i++)
  {
    for(j= 0; j < width_pixels; j++)
    {
      lcd_write_data_u16(fColor);
    }
  }
}

/*******************************************************************************
* Function Name: lcd_draw_pixel
********************************************************************************
* Summary: Draws a single pixel at x,y
* Returns:
*  Nothing
*******************************************************************************/
void lcd_draw_pixel(uint16_t x,
                    uint16_t y,
                    uint16_t fg_color)
{
    lcd_set_pos(x, x, y, y);

    lcd_begin();

    lcd_write_data_u16(fg_color);

    lcd_end();
}


/*******************************************************************************
* Function Name: lcd_draw_image
********************************************************************************
* Summary: Prints an image centered at the coordinates set by x_start, y_start
* Returns:
*  Nothing
*******************************************************************************/
void lcd_draw_image(
  uint16_t x_start,                 // X coordinate starting address
  uint16_t y_start,                 // Y coordinate starting address
  uint16_t width_pixels,            // image width
  uint16_t height_pixels,           // image height
  const uint8_t *image,             // bitmap of the image
  uint16_t fColor,                  // foreground color
  uint16_t bColor,                  // background color
  bool centered                     // Center the image on the provided coordinates
)
{
  uint16_t i,j;
  uint8_t data= 0;
  uint16_t byte_index;
  uint16_t bytes_per_row;
  uint16_t x0;
  uint16_t x1;
  uint16_t y0;
  uint16_t y1;

  lcd_get_coordinates(
    x_start, 
    y_start, 
    width_pixels, 
    height_pixels, 
    &x0, 
    &x1, 
    &y0, 
    &y1,
    centered
  ); 

  lcd_set_pos(x0, x1, y0, y1);

  bytes_per_row = width_pixels / 8;
  if( (width_pixels % 8) != 0)
  {
    bytes_per_row++;
  }

  for (i=0;i< height_pixels ;i++)
  {
        for(j= 0; j < width_pixels; j++)
        {
            if( (j %8) == 0)
            {
              byte_index = (i*bytes_per_row) + j/8;
              data = image[byte_index];
            }
            if ( data & 0x80)
            {
                lcd_write_data_u16(fColor);
            }
            else
            {
                lcd_write_data_u16(bColor);
            }
            data  = data << 1;
        }
  }
}

/*******************************************************************************
* Function Name: lcd_config_screen
********************************************************************************
* Summary: After the configuration of the gpio pins, this function configures
*          the internal LCD controller chip.
* Returns:
*  Nothing
*******************************************************************************/
void lcd_config_screen(void)
{
    lcd_begin();
    lcd_write_cmd_u8(0xff);
    lcd_write_data_u8(0xa5);
    lcd_write_cmd_u8(0x9a);
    lcd_write_data_u8(0x08);
    lcd_write_cmd_u8(0x9b);
    lcd_write_data_u8(0x08);
    lcd_write_cmd_u8(0x9c);
    lcd_write_data_u8(0xb0);
    lcd_write_cmd_u8(0x9d);
    lcd_write_data_u8(0x16);
    lcd_write_cmd_u8(0x9e);
    lcd_write_data_u8(0xc4);
    lcd_write_cmd_u8(0x8f);
    lcd_write_data_u8(0x55);
    lcd_write_data_u8(0x04);
    lcd_write_cmd_u8(0x84);
    lcd_write_data_u8(0x90);
    lcd_write_cmd_u8(0x83);
    lcd_write_data_u8(0x7b);
    lcd_write_cmd_u8(0x85);
    lcd_write_data_u8(0x33);
    lcd_write_cmd_u8(0x60);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0x70);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0x61);
    lcd_write_data_u8(0x02);
    lcd_write_cmd_u8(0x71);
    lcd_write_data_u8(0x02);
    lcd_write_cmd_u8(0x62);
    lcd_write_data_u8(0x04);
    lcd_write_cmd_u8(0x72);
    lcd_write_data_u8(0x04);
    lcd_write_cmd_u8(0x6c);
    lcd_write_data_u8(0x29);
    lcd_write_cmd_u8(0x7c);
    lcd_write_data_u8(0x29);
    lcd_write_cmd_u8(0x6d);
    lcd_write_data_u8(0x31);
    lcd_write_cmd_u8(0x7d);
    lcd_write_data_u8(0x31);
    lcd_write_cmd_u8(0x6e);
    lcd_write_data_u8(0x0f);
    lcd_write_cmd_u8(0x7e);
    lcd_write_data_u8(0x0f);
    lcd_write_cmd_u8(0x66);
    lcd_write_data_u8(0x21);
    lcd_write_cmd_u8(0x76);
    lcd_write_data_u8(0x21);
    lcd_write_cmd_u8(0x68);
    lcd_write_data_u8(0x3A);
    lcd_write_cmd_u8(0x78);
    lcd_write_data_u8(0x3A);
    lcd_write_cmd_u8(0x63);
    lcd_write_data_u8(0x07);
    lcd_write_cmd_u8(0x73);
    lcd_write_data_u8(0x07);
    lcd_write_cmd_u8(0x64);
    lcd_write_data_u8(0x05);
    lcd_write_cmd_u8(0x74);
    lcd_write_data_u8(0x05);
    lcd_write_cmd_u8(0x65);
    lcd_write_data_u8(0x02);
    lcd_write_cmd_u8(0x75);
    lcd_write_data_u8(0x02);
    lcd_write_cmd_u8(0x67);
    lcd_write_data_u8(0x23);
    lcd_write_cmd_u8(0x77);
    lcd_write_data_u8(0x23);
    lcd_write_cmd_u8(0x69);
    lcd_write_data_u8(0x08);
    lcd_write_cmd_u8(0x79);
    lcd_write_data_u8(0x08);
    lcd_write_cmd_u8(0x6a);
    lcd_write_data_u8(0x13);
    lcd_write_cmd_u8(0x7a);
    lcd_write_data_u8(0x13);
    lcd_write_cmd_u8(0x6b);
    lcd_write_data_u8(0x13);
    lcd_write_cmd_u8(0x7b);
    lcd_write_data_u8(0x13);
    lcd_write_cmd_u8(0x6f);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0x7f);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0x50);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0x52);
    lcd_write_data_u8(0xd6);
    lcd_write_cmd_u8(0x53);
    lcd_write_data_u8(0x08);
    lcd_write_cmd_u8(0x54);
    lcd_write_data_u8(0x08);
    lcd_write_cmd_u8(0x55);
    lcd_write_data_u8(0x1e);
    lcd_write_cmd_u8(0x56);
    lcd_write_data_u8(0x1c);
    lcd_write_cmd_u8(0xa0);
    lcd_write_data_u8(0x2b);
    lcd_write_data_u8(0x24);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0xa1);
    lcd_write_data_u8(0x87);
    lcd_write_cmd_u8(0xa2);
    lcd_write_data_u8(0x86);
    lcd_write_cmd_u8(0xa5);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0xa6);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0xa7);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0xa8);
    lcd_write_data_u8(0x36);
    lcd_write_cmd_u8(0xa9);
    lcd_write_data_u8(0x7e);
    lcd_write_cmd_u8(0xaa);
    lcd_write_data_u8(0x7e);
    lcd_write_cmd_u8(0xB9);
    lcd_write_data_u8(0x85);
    lcd_write_cmd_u8(0xBA);
    lcd_write_data_u8(0x84);
    lcd_write_cmd_u8(0xBB);
    lcd_write_data_u8(0x83);
    lcd_write_cmd_u8(0xBC);
    lcd_write_data_u8(0x82);
    lcd_write_cmd_u8(0xBD);
    lcd_write_data_u8(0x81);
    lcd_write_cmd_u8(0xBE);
    lcd_write_data_u8(0x80);
    lcd_write_cmd_u8(0xBF);
    lcd_write_data_u8(0x01);
    lcd_write_cmd_u8(0xC0);
    lcd_write_data_u8(0x02);
    lcd_write_cmd_u8(0xc1);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0xc2);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0xc3);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0xc4);
    lcd_write_data_u8(0x33);
    lcd_write_cmd_u8(0xc5);
    lcd_write_data_u8(0x7e);
    lcd_write_cmd_u8(0xc6);
    lcd_write_data_u8(0x7e);
    lcd_write_cmd_u8(0xC8);
    lcd_write_data_u8(0x33);
    lcd_write_data_u8(0x33);
    lcd_write_cmd_u8(0xC9);
    lcd_write_data_u8(0x68);
    lcd_write_cmd_u8(0xCA);
    lcd_write_data_u8(0x69);
    lcd_write_cmd_u8(0xCB);
    lcd_write_data_u8(0x6a);
    lcd_write_cmd_u8(0xCC);
    lcd_write_data_u8(0x6b);
    lcd_write_cmd_u8(0xCD);
    lcd_write_data_u8(0x33);
    lcd_write_data_u8(0x33);
    lcd_write_cmd_u8(0xCE);
    lcd_write_data_u8(0x6c);
    lcd_write_cmd_u8(0xCF);
    lcd_write_data_u8(0x6d);
    lcd_write_cmd_u8(0xD0);
    lcd_write_data_u8(0x6e);
    lcd_write_cmd_u8(0xD1);
    lcd_write_data_u8(0x6f);
    lcd_write_cmd_u8(0xAB);
    lcd_write_data_u8(0x03);
    lcd_write_data_u8(0x67);
    lcd_write_cmd_u8(0xAC);
    lcd_write_data_u8(0x03);
    lcd_write_data_u8(0x6b);
    lcd_write_cmd_u8(0xAD);
    lcd_write_data_u8(0x03);
    lcd_write_data_u8(0x68);
    lcd_write_cmd_u8(0xAE);
    lcd_write_data_u8(0x03);
    lcd_write_data_u8(0x6c);
    lcd_write_cmd_u8(0xb3);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0xb4);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0xb5);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0xB6);
    lcd_write_data_u8(0x32);
    lcd_write_cmd_u8(0xB7);
    lcd_write_data_u8(0x7e);
    lcd_write_cmd_u8(0xB8);
    lcd_write_data_u8(0x7e);
    lcd_write_cmd_u8(0xe0);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0xe1);
    lcd_write_data_u8(0x03);
    lcd_write_data_u8(0x0f);
    lcd_write_cmd_u8(0xe2);
    lcd_write_data_u8(0x04);
    lcd_write_cmd_u8(0xe3);
    lcd_write_data_u8(0x01);
    lcd_write_cmd_u8(0xe4);
    lcd_write_data_u8(0x0e);
    lcd_write_cmd_u8(0xe5);
    lcd_write_data_u8(0x01);
    lcd_write_cmd_u8(0xe6);
    lcd_write_data_u8(0x19);
    lcd_write_cmd_u8(0xe7);
    lcd_write_data_u8(0x10);
    lcd_write_cmd_u8(0xe8);
    lcd_write_data_u8(0x10);
    lcd_write_cmd_u8(0xea);
    lcd_write_data_u8(0x12);
    lcd_write_cmd_u8(0xeb);
    lcd_write_data_u8(0xd0);
    lcd_write_cmd_u8(0xec);
    lcd_write_data_u8(0x04);
    lcd_write_cmd_u8(0xed);
    lcd_write_data_u8(0x07);
    lcd_write_cmd_u8(0xee);
    lcd_write_data_u8(0x07);
    lcd_write_cmd_u8(0xef);
    lcd_write_data_u8(0x09);
    lcd_write_cmd_u8(0xf0);
    lcd_write_data_u8(0xd0);
    lcd_write_cmd_u8(0xf1);
    lcd_write_data_u8(0x0e);
    lcd_write_data_u8(0x17);
    lcd_write_cmd_u8(0xf2);
    lcd_write_data_u8(0x2c);
    lcd_write_data_u8(0x1b);
    lcd_write_data_u8(0x0b);
    lcd_write_data_u8(0x20);
    lcd_write_cmd_u8(0xe9);
    lcd_write_data_u8(0x29);
    lcd_write_cmd_u8(0xec);
    lcd_write_data_u8(0x04);
    lcd_write_cmd_u8(0x35);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0x44);
    lcd_write_data_u8(0x00);
    lcd_write_data_u8(0x10);
    lcd_write_cmd_u8(0x46);
    lcd_write_data_u8(0x10);
    lcd_write_cmd_u8(0xff);
    lcd_write_data_u8(0x00);
    lcd_write_cmd_u8(0x3a);
    lcd_write_data_u8(0x05);
    lcd_write_cmd_u8(0x36);
    lcd_write_data_u8(0xA0);  // MV|MY landscape; 0x60 (with y offset 12) rotates 180
    lcd_write_cmd_u8(0x11);
    lcd_end();
    cyhal_system_delay_ms(120);
    lcd_begin();
    lcd_write_cmd_u8(0x29);
    lcd_end();
}


/*******************************************************************************
* Function Name: lcd_config_gpio
********************************************************************************
* Summary: Configures the GPIO pins used to implement the 8080 interface on the
*          LCD display
*
* Parameters
*
* Return:
*  Nothing
*******************************************************************************/
cy_rslt_t lcd_config_gpio(void)
{
    cy_rslt_t result;

    // Backlight initially off
    result = cyhal_gpio_init(LCD_PIN_BLK,
                            CYHAL_GPIO_DIR_OUTPUT,
                            CYHAL_GPIO_DRIVE_STRONG,
                            0);
    if (result != CY_RSLT_SUCCESS) return result;

    // Data/Command initially high
    result = cyhal_gpio_init(LCD_PIN_DC,
                            CYHAL_GPIO_DIR_OUTPUT,
                            CYHAL_GPIO_DRIVE_STRONG,
                            1);
    if (result != CY_RSLT_SUCCESS) return result;

    // Chip select initially high (inactive)
    result = cyhal_gpio_init(LCD_PIN_CS,
                            CYHAL_GPIO_DIR_OUTPUT,
                            CYHAL_GPIO_DRIVE_STRONG,
                            1);
    if (result != CY_RSLT_SUCCESS) return result;

    return CY_RSLT_SUCCESS;
}



/*******************************************************************************
* Function Name:lcd_initialize
********************************************************************************
* Summary: Configures the LCD screen and displays a default image              *
* Parameters
*
* Return:
*  Nothing
*******************************************************************************/
cy_rslt_t lcd_initialize(void)
{
    cy_rslt_t result;

    result = lcd_config_gpio();
    if (result != CY_RSLT_SUCCESS)
        return result;

    result = spi_lcd_init();
    if (result != CY_RSLT_SUCCESS)
        return result;

    // Keep backlight off during initialization
    cyhal_gpio_write(LCD_PIN_BLK, 0);

    lcd_config_screen();
    lcd_clear_screen(LCD_COLOR_WHITE);  // task_lcd draws black text on white

    // Turn on backlight after drawing
    cyhal_gpio_write(LCD_PIN_BLK, 1);

    return CY_RSLT_SUCCESS;
}

/* Recover a panel that has gone black or garbled, without rebooting the PSoC.
 * Call only from the LCD task. */
void lcd_reset(uint16_t color)
{
    lcd_begin();
    lcd_write_cmd_u8(LCD_CMD_SOFTWARE_RESET);
    lcd_end();
    cyhal_system_delay_ms(150);

    lcd_config_screen();
    lcd_clear_screen(color);
    cyhal_gpio_write(LCD_PIN_BLK, 1);
}

/* Same as lcd_draw_image but scaled by 3/2 (nearest neighbor, never centered). */
void lcd_draw_image_x1_5(
  uint16_t x_start, uint16_t y_start,
  uint16_t width_pixels, uint16_t height_pixels,
  const uint8_t *image, uint16_t fColor, uint16_t bColor)
{
  uint16_t w = width_pixels * 3 / 2, h = height_pixels * 3 / 2;
  uint16_t bytes_per_row = (width_pixels + 7) / 8;

  lcd_set_pos(x_start, x_start + w - 1, y_start, y_start + h - 1);
  for (uint16_t oy = 0; oy < h; oy++)
  {
    const uint8_t *row = &image[(oy * 2 / 3) * bytes_per_row];
    for (uint16_t ox = 0; ox < w; ox++)
    {
      uint16_t sx = ox * 2 / 3;
      lcd_write_data_u16((row[sx / 8] << (sx % 8)) & 0x80 ? fColor : bColor);
    }
  }
}

