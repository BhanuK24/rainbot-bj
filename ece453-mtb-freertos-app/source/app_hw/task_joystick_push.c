#include "main.h"

 #include "task_joystick_push.h"
 #include "joystick.h"
 #include "task_console.h"

QueueHandle_t Queue_Joystick_Press = NULL;


bool task_joystick_get_press(bool *pressed)
{
    if (pressed == NULL || Queue_Joystick_Press == NULL)
    {
        return false;
    }

    return xQueueReceive(
        Queue_Joystick_Press,
        pressed,
        0
    ) == pdTRUE;
}


 /**
  * @brief 
  *  Task used to monitor the joystick button
  * @param arg 
  */
void task_joystick_push(void *arg)
{
    (void)arg;

    while (1)
    {
        //bool pin_value = cyhal_gpio_read(PIN_ANALOG_JOY_PUSH);

        //task_debug_printf(info,"Button GPIO: %d", (int)pin_value);

        vTaskDelay(pdMS_TO_TICKS(500));
    }
}




bool task_joystick_push_init(void)
{
    BaseType_t result;

    Queue_Joystick_Press = xQueueCreate(1, sizeof(bool));

    if (Queue_Joystick_Press == NULL)
    {
        return false;
    }

    result = xTaskCreate(
        task_joystick_push,
        "Joystick Push Button Task",
        configMINIMAL_STACK_SIZE,
        NULL,
        tskIDLE_PRIORITY + 1,
        NULL
    );

    if (result != pdPASS)
    {
        vQueueDelete(Queue_Joystick_Press);
        Queue_Joystick_Press = NULL;
        return false;
    }

    return true;
}
