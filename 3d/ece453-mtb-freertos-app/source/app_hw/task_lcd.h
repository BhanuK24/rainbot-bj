/**
 * @file task_lcd.h
 * 
 */

#ifndef __TASK_LCD_H__
#define __TASK_LCD_H__

#include "main.h"

#include "lcd.h"
#include "lcd_console.h"

#define LCD_MSG_MAX_LENGTH 32

typedef enum {
    LCD_CMD_CLEAR_SCREEN,
    LCD_CMD_DRAW_STRING,
    LCD_CMD_RESET,         /* re-init the panel, white background */
    LCD_CMD_WIN_ANIM       /* rainbow (or bg/black flash if bg set); flashes text on line 2; caller must redraw line 2 after */
} lcd_command_t;

typedef enum {
    LCD_CMD_STATUS_SUCCESS = 1,
    LCD_CMD_STATUS_ERROR = -1,
} lcd_cmd_status_t;

#define LCD_MSG_MAX_LENGTH 32

typedef struct
{
    lcd_command_t command;
    uint8_t line;
    uint16_t x_offset;
    uint16_t fg;       /* DRAW_STRING: 0 = normal; a color = draw over the line without erasing it */
    uint16_t bg;       /* CLEAR_SCREEN: new background color, kept for later strings */
    char text[LCD_MSG_MAX_LENGTH];
} lcd_msg_t;


/* FreeRTOS Queue for LCD messages */
extern QueueHandle_t xQueue_LCD;

/* LCD Task */
void task_lcd(void *pvParameters);

/* LCD Task Initialization */
bool task_lcd_init(void);

#endif /* __TASK_LCD_H__ */
