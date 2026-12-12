/**
 * @file lcd_console.c
 */
 #include "lcd_console.h"
 #include "lcd.h"
 #include "lcd-font.h"

uint16_t lcd_width = LCD_COLS;

 /**
  * @brief Erases a line from the LCD console
  * 
  * @param x_offset 
  */
 static void lcd_console_erase_line(uint8_t x_offset, uint8_t line)
{
    uint16_t y_offset = line * LCD_CONSOLE_LINE_HEIGHT;
    lcd_draw_rectangle(
        x_offset, 
        y_offset, 
        lcd_width - x_offset,
        LCD_CONSOLE_LINE_HEIGHT, 
        LCD_COLOR_BLACK, 
        false);
}

/**
 * @brief Draw a character to the LCD.  The character will only be displayed if it will be 
 * fully rendered on the screen.
 * 
 * @param x 
 * @param y 
 * @param c 
 * @param color_fg 
 * @param color_bg 
 * @return true 
 * @return false 
 */ 

 static bool lcd_console_draw_char(uint16_t *x, uint16_t y, char c, uint16_t color_fg, uint16_t color_bg)
{
    if (x == NULL)
    {
        return false;
    }

    if (c < Consolas_20ptFontInfo.start_char)
    {
        return false;
    }

    uint16_t char_index = c - Consolas_20ptFontInfo.start_char; // Calculate the index of the character in the font
    uint16_t bitmap_height_ = Consolas_20ptFontInfo.height;  // Get the bitmap height
    uint16_t bitmap_offset = Consolas_20ptDescriptors[char_index].offset; // Get the bitmap offset
    uint16_t bitmap_width = Consolas_20ptDescriptors[char_index].width; // Get the bitmap width
    uint8_t *bitmap = (uint8_t *)&Consolas_20ptBitmaps[bitmap_offset]; // Get the bitmap pointer

    // Check to see if the width of the charater bitmap plus the offset is greater than 320
    if (*x + bitmap_width > LCD_COLS ||
        y + bitmap_height_ > LCD_ROWS)
    {
        return false;
    }

    // Draw the image
    lcd_draw_image(
        *x, 
        y, 
        bitmap_width, 
        bitmap_height_, 
        bitmap, 
        color_fg, 
        color_bg, 
        false);

    *x += bitmap_width; // Move the x offset for the next character

    return true;
}

bool lcd_console_draw_string(
    lcd_console_payload_t *payload,
    uint8_t line,
    uint16_t bg_color)
{
    if (payload == NULL ||
        payload->message == NULL ||
        payload->length == 0)
    {
        return false;
    }

    if (line >= LCD_CONSOLE_MAX_LINES)
    {
        return false;
    }

    uint16_t fg_color = payload->fg_color ? payload->fg_color :
        bg_color == LCD_COLOR_WHITE ? LCD_COLOR_BLACK : LCD_COLOR_WHITE;

    uint16_t x_offset = payload->x_offset;

    uint16_t y_offset =
        line * LCD_CONSOLE_LINE_HEIGHT;

    for (uint16_t i = 0; i < payload->length; i++)
    {
        if (!lcd_console_draw_char(
                &x_offset,
                y_offset,
                payload->message[i],
                fg_color,
                bg_color))
        {
            return false;
        }
    }

    return true;
}

/* White text at 1.5x on bg, horizontally centered, top edge at y. Skips
 * characters outside the font; stops when the next one would not fit. */
void lcd_console_draw_banner(const char *msg, uint16_t y, uint16_t bg)
{
    const uint16_t h = Consolas_20ptFontInfo.height;
    uint16_t total = 0;

    for (const char *c = msg; *c; ++c)
        if (*c >= Consolas_20ptFontInfo.start_char)
            total += Consolas_20ptDescriptors[*c - Consolas_20ptFontInfo.start_char].width * 3 / 2;
    uint16_t x = total < LCD_COLS ? (LCD_COLS - total) / 2 : 0;

    for (const char *c = msg; *c; ++c)
    {
        if (*c < Consolas_20ptFontInfo.start_char) continue;
        uint16_t i = *c - Consolas_20ptFontInfo.start_char;
        uint16_t w = Consolas_20ptDescriptors[i].width;
        if (x + w * 3 / 2 > LCD_COLS) break;
        lcd_draw_image_x1_5(x, y, w, h, &Consolas_20ptBitmaps[Consolas_20ptDescriptors[i].offset],
                            LCD_COLOR_WHITE, bg);
        x += w * 3 / 2;
    }
}

