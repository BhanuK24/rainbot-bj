/**
 * @file task_lcd.c
 * 
 */

 #include "task_lcd.h"
 #include "lcd_console.h"
 #include "task_console.h"
 #include <string.h>

#define WIN_ANIM_FRAMES 8 /* each frame repaints ~300x40 px; lower for a shorter animation */

/* FreeRTOS Queue for LCD messages */
QueueHandle_t xQueue_LCD;

/* LCD Task */

void task_lcd(void *pvParameters)
{
    (void)pvParameters;

    lcd_msg_t lcd_msg;
    uint16_t bg_color = LCD_COLOR_WHITE;

    /* Runs here, not in task_lcd_init(): the bit-banged clear takes a while */
    if (lcd_initialize() != CY_RSLT_SUCCESS)
    {
        task_print_warning("LCD init failed (pin in use?)");
        vTaskDelete(NULL);
    }
    task_print("LCD ready: backlight on (P10_4 high)\r\n");

    while (1)
    {
        if (xQueueReceive(
                xQueue_LCD,
                &lcd_msg,
                portMAX_DELAY) == pdTRUE)
        {
            switch (lcd_msg.command)
            {
                case LCD_CMD_CLEAR_SCREEN:
                    bg_color = lcd_msg.bg;
                    lcd_clear_screen(bg_color);
                    break;
                    break;

                case LCD_CMD_RESET:
                    bg_color = LCD_COLOR_WHITE;
                    lcd_reset(bg_color);
                    task_print("LCD reset done\r\n");
                    break;

                case LCD_CMD_WIN_ANIM:
                {
                    /* Cycle the 1.5x text's background through the rainbow, starting on line 2 (40px: spills into line 3). Only
                     * the glyph cells are repainted (no full-screen fill: the
                     * bit-banged LCD takes ~1s+ for that). Caller redraws lines 2-3 after. */
                    static const uint16_t rainbow[] = {LCD_COLOR_RED, LCD_COLOR_ORANGE, 0x0400,
                                                       LCD_COLOR_BLUE2, LCD_COLOR_BLUE, LCD_COLOR_MAGENTA};
                    /* bg set = flash between that color and black (loss) instead of the rainbow */
                    for (uint8_t i = 0; i < WIN_ANIM_FRAMES; ++i)
                        lcd_console_draw_banner(lcd_msg.text, 2 * LCD_CONSOLE_LINE_HEIGHT,
                                                lcd_msg.bg ? (i % 2 ? LCD_COLOR_BLACK : lcd_msg.bg) : rainbow[i % 6]);
                    break;
                }

                case LCD_CMD_DRAW_STRING:
                {
                    lcd_console_payload_t payload = {
                        .x_offset = lcd_msg.x_offset,
                        .y_offset = 0,
                        .message = lcd_msg.text,
                        .length = strlen(lcd_msg.text),
                        .fg_color = lcd_msg.fg
                    };

                    if (lcd_msg.fg == 0) lcd_draw_rectangle(
                        0,
                        lcd_msg.line * LCD_CONSOLE_LINE_HEIGHT,
                        LCD_COLS,
                        LCD_CONSOLE_LINE_HEIGHT,
                        bg_color,
                        false
                    );

                    lcd_console_draw_string(
                        &payload,
                        lcd_msg.line,
                        bg_color
                    );

                    break;
                }

                default:
                    break;
            }
        }
    }
}


/* LCD Task Initialization */
bool task_lcd_init(void){
    BaseType_t result;
    xQueue_LCD = xQueueCreate(20, sizeof(lcd_msg_t));
    if(xQueue_LCD == NULL)
    {
        return false;
    }

    result= xTaskCreate(
        task_lcd,                       // Task function
        "LCD Task",                     // Task name
        configMINIMAL_STACK_SIZE*5,    // Stack size
        NULL,                           // Task parameters
        tskIDLE_PRIORITY+1,              // Task priority
        NULL                            // Task handle
    );

    if(result != pdPASS)
    {
        return false;
    }   

    return true;
}
