/**
 * @file main.c
 * @author Joe Krachey (jkrachey@wisc.edu)
 * @brief 
 * @version 0.1
 * @date 2024-05-14
 * 
 * @copyright Copyright (c) 2024
 * 
 */
#include "main.h"
#include "source/app_hw/i2c.h"
#include "source/app_hw/task_console.h"
#include "source/app_hw/task_blink.h"
#include "source/app_hw/task_tof.h"
#include "source/app_hw/task_eeprom.h"
#include "source/app_hw/task_veml6030.h"
#include "source/app_hw/task_blackjack.h"
#include "source/app_hw/task_pi_uart.h"
#include "source/app_hw/task_pi_echo.h"
#include "source/app_hw/task_cap_touch.h"
#include "source/app_hw/task_audio.h"
#include "source/app_hw/task_imu.h"
#include "source/app_hw/task_servo.h"
#include "source/app_hw/task_lcd.h"

/* Uncomment for the Pi-terminal echo demo (replaces the blackjack UART task) */
// #define DEMO_PI_ECHO

int main(void)
{
    cy_rslt_t rslt;

    /* Initialize the device and board peripherals */
    rslt = cybsp_init() ;
    CY_ASSERT(rslt == CY_RSLT_SUCCESS);

    __enable_irq();

    task_console_init();

    /* Pin map: cap touch I2C = site 1 (P9_0/P9_1), LCD = site 0 (see LCD_PIN_*
     * in spi.h), Pi UART = site 2 (P6_4 RX / P6_5 TX). P5_0/P5_1 are the USB console. */
    rslt = i2c_init(MODULE_SITE_1);
    CY_ASSERT(rslt == CY_RSLT_SUCCESS);
    task_cap_touch_init();
    task_blink_init();

    /* LCD: bit-banged on module site 0 (P10_0-P10_4) */
    bool lcd_ok = task_lcd_init();
    CY_ASSERT(lcd_ok);
    (void)lcd_ok;

    task_blackjack_init();

    /* Also on the shared site 1 I2C bus (addresses: CAP1114 0x28, VEML6030 0x10, EEPROM 0x50) */
    task_eeprom_init();
    task_veml6030_init();

    /* Audio: DAC on P9_6 (CLI: audio <vol> <hz> | audio off) */
    task_audio_init();

    /* IMU on the shared site 1 I2C bus (0x6A), INT1 on P9_4 */
    task_imu_init();

    /* Not connected right now.
    task_tof_init();
    */

    /* Servos on P12_7 / P12_6 / P0_5 (see SERVO_PIN_* in task_servo.h): center at
     * boot, then act out hit / stand / double / split. */
    task_servo_init();

#ifdef DEMO_PI_ECHO /* demo: print Pi output; pins can't be shared with task_pi_uart */
    task_pi_echo_init();
#else
    task_pi_uart_init(); /* after blackjack: it forwards cards to that task */
#endif

    /* Start the FreeRTOS scheduler */
    vTaskStartScheduler();
    
    for (;;)
    {
    }
}

/* [] END OF FILE */