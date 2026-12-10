#include "main.h"

 #include "task_joystick.h"
 #include "joystick.h"
 #include "task_console.h"

 QueueHandle_t Queue_Joystick = NULL;

/* Message lookup table for joystick positions */
const char * const joystick_pos_names[] = {
    "Center",
    "Left",
    "Right",
    "Up",
    "Down",
    "Upper Left",
    "Upper Right",
    "Lower Left",
    "Lower Right"
};

joystick_position_t task_joystick_get_pos(){
     joystick_position_t position = JOYSTICK_POS_CENTER;

    if (Queue_Joystick != NULL)
    {
        xQueuePeek(
            Queue_Joystick,
            &position,
            pdMS_TO_TICKS(50)
        );
    }

    return position;
}


 /**
  * @brief 
  *  Task used to monitor the joystick
  * @param arg 
  */
void task_joystick(void *arg)
{
    joystick_position_t prev_position = JOYSTICK_POS_CENTER;
    (void)arg;

    while(1)
    {
        vTaskDelay(pdMS_TO_TICKS(100));

        joystick_position_t position = joystick_get_pos();

        // Debug joystick position
        if(position != prev_position)
        {
            prev_position = position;
            xQueueOverwrite(Queue_Joystick, &position);
        }
    }
}



bool task_joystick_init(void)
{
    BaseType_t result;

    Queue_Joystick = xQueueCreate(1, sizeof(joystick_position_t));

    if(Queue_Joystick == NULL)
    {
        return false;
    }

    // Create the joystick task
    result = xTaskCreate(
        task_joystick, 
        "Joystick Task", 
        configMINIMAL_STACK_SIZE, 
        NULL, 
        tskIDLE_PRIORITY + 1, 
        NULL
    );

    if (result != pdPASS)
    {
        vQueueDelete(Queue_Joystick);
        Queue_Joystick = NULL;
        return false;
    }
    
    return true;
}
