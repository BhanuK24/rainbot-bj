#ifndef __ECE353_GPIO_LCD_H__
#define __ECE353_GPIO_LCD_H__

#include <stdint.h>
#include <stdbool.h>
#include "cy_pdl.h"
#include "cyhal.h"
#include "cybsp.h"
#include <stdio.h>
#include "ece453_pins.h"
#include "lcd-font.h"
#include "lcd.h"
#include "spi.h"

// Landscape: panel is natively 142x428 portrait, MADCTL MV swaps axes
#define LCD_ROWS  142
#define LCD_COLS  428

#define LCD_COLOR_WHITE			0xFFFF
#define LCD_COLOR_BLACK			0x0000
#define LCD_COLOR_RED			  0xF800
#define LCD_COLOR_GREEN			0x07E0
#define LCD_COLOR_GREEN2		0xB723
#define LCD_COLOR_BLUE			0x001F
#define LCD_COLOR_BLUE2			0x051D
#define LCD_COLOR_YELLOW		0xFFE0
#define LCD_COLOR_ORANGE		0xFBE4
#define LCD_COLOR_CYAN			0x07FF
#define LCD_COLOR_MAGENTA		0xA254
#define LCD_COLOR_GRAY			0x7BEF
#define LCD_COLOR_BROWN			0xBBCA


// Basic commands
#define LCD_CMD_NOOP                       0x00
#define LCD_CMD_SOFTWARE_RESET             0x01
#define LCD_CMD_ENTER_SLEEP_MODE           0x10
#define LCD_CMD_SLEEP_OUT                  0x11
#define LCD_CMD_NORMAL_DISPLAY_MODE_ON     0x13
#define LCD_CMD_EXTENDED_COMMAND_ENABLE    0xFF

// Display control
#define LCD_CMD_DISPLAY_INVERSION_OFF      0x20
#define LCD_CMD_DISPLAY_INVERSION_ON       0x21
#define LCD_CMD_DISPLAY_OFF                0x28
#define LCD_CMD_DISPLAY_ON                 0x29

// Memory addressing
#define LCD_CMD_SET_COLUMN_ADDR            0x2A
#define LCD_CMD_SET_PAGE_ADDR              0x2B
#define LCD_CMD_MEMORY_WRITE               0x2C
#define LCD_CMD_MEMORY_ACCESS_CONTROL      0x36
#define LCD_CMD_PIXEL_FORMAT_SET           0x3A
#define LCD_CMD_WRITE_MEMORY_CONTINUE      0x3C

cy_rslt_t spi_lcd_init(void);

void spi_lcd_write(uint8_t data);

typedef struct {
    uint16_t x;            // X coordinate
    uint16_t y;            // Y coordinate
} lcd_coord_t;

/*******************************************************************************
* Function Name: lcd_set_pos
********************************************************************************
* Summary: Sets the boundries of the active portion of the screen.  When data
*          is written to the LCD, it will be written at addr of x0,y0.
*
* Return:
*  Nothing
*******************************************************************************/
void lcd_set_pos(
  uint16_t x0,    // X coordinate for the start of the box
  uint16_t x1,    // X coordinate for the end of the box
  uint16_t y0,    // Y coordinate for the start of the box
  uint16_t y1     // Y coordinate for the end of the box
);

/*******************************************************************************
* Function Name: lcd_clear_screen
********************************************************************************
* Summary: clears the entire screen with the provided color.
*
* Return:
*  Nothing
*******************************************************************************/
void lcd_clear_screen(
  uint16_t bColor   //  Color to paint the entire screen with
);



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
);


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
);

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
cy_rslt_t lcd_config_gpio(void);

/*******************************************************************************
* Function Name: lcd_config_screen
********************************************************************************
* Summary: After the configuration of the gpio pins, this function configures
*          the internal LCD controller chip.
* Returns:
*  Nothing
*******************************************************************************/
void lcd_config_screen(void);
void lcd_reset(uint16_t color); /* re-run panel setup and fill with color */

/*******************************************************************************
* Function Name:lcd_initialize
********************************************************************************
* Summary: Configures the LCD screen and displays a default image              *
* Parameters
* Return:
*  Nothing
*******************************************************************************/
cy_rslt_t lcd_initialize(void);

void lcd_draw_image_x1_5(
  uint16_t x_start, uint16_t y_start,
  uint16_t width_pixels, uint16_t height_pixels,
  const uint8_t *image, uint16_t fColor, uint16_t bColor);

#endif /* ECE453__GPIO_LCD_H_ */
