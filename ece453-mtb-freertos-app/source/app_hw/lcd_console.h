 #ifndef LCD_CONSOLE_H
 #define LCD_CONSOLE_H

#include "main.h"


 #include <stdint.h>
 #include <stdbool.h>

 #define LCD_CONSOLE_MAX_LINES 5
 #define LCD_CONSOLE_LINE_HEIGHT 28 // Height of each line in pixels

 typedef struct {
     uint16_t x_offset;
     uint16_t y_offset;
     char *message;
     uint16_t length;
     uint16_t fg_color; /* 0 = black or white to suit the background */
 } lcd_console_payload_t;

bool lcd_console_draw_string(lcd_console_payload_t *payload, uint8_t line, uint16_t bg_color);
void lcd_console_draw_banner(const char *msg, uint16_t y, uint16_t bg);

 #endif /* LCD_CONSOLE_H */
