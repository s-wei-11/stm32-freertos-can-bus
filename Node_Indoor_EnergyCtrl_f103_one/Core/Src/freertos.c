/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * File Name          : freertos.c
  * Description        : Code for freertos applications
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */

/* Includes ------------------------------------------------------------------*/
#include "FreeRTOS.h"
#include "task.h"
#include "main.h"
#include "cmsis_os.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdint.h>
#include "function.h"
#include "stdio.h"
#include "can_app.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
/* USER CODE BEGIN Variables */

/* USER CODE END Variables */
/* Definitions for Key_Task */
osThreadId_t Key_TaskHandle;
const osThreadAttr_t Key_Task_attributes = {
  .name = "Key_Task",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityHigh,
};
/* Definitions for Light_Task */
osThreadId_t Light_TaskHandle;
const osThreadAttr_t Light_Task_attributes = {
  .name = "Light_Task",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityLow,
};
/* Definitions for Sensor_Task */
osThreadId_t Sensor_TaskHandle;
const osThreadAttr_t Sensor_Task_attributes = {
  .name = "Sensor_Task",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityLow,
};
/* Definitions for Can_Task */
osThreadId_t Can_TaskHandle;
const osThreadAttr_t Can_Task_attributes = {
  .name = "Can_Task",
  .stack_size = 128 * 4,
  .priority = (osPriority_t) osPriorityLow,
};
/* Definitions for Can_queue */
osMessageQueueId_t Can_queueHandle;
const osMessageQueueAttr_t Can_queue_attributes = {
  .name = "Can_queue"
};

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN FunctionPrototypes */

/* USER CODE END FunctionPrototypes */

void vKey_Task(void *argument);
void vLight_Task(void *argument);
void vSensor_Task(void *argument);
void vCan_Task(void *argument);

void MX_FREERTOS_Init(void); /* (MISRA C 2004 rule 8.1) */

/* Hook prototypes */
void vApplicationStackOverflowHook(xTaskHandle xTask, signed char *pcTaskName);

/* USER CODE BEGIN 4 */
void vApplicationStackOverflowHook(xTaskHandle xTask, signed char *pcTaskName)
{
   /* Run time stack overflow checking is performed if
   configCHECK_FOR_STACK_OVERFLOW is defined to 1 or 2. This hook function is
   called if a stack overflow is detected. */
   volatile signed  char * task_name = pcTaskName;
   uint16_t i=0;
   printf("栈溢出-Task:%s",task_name);
  while(1)
   {
      if(i%50000==0)
      {
         HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_15);    //提示
      }
      i++;
   }

}
/* USER CODE END 4 */

/**
  * @brief  FreeRTOS initialization
  * @param  None
  * @retval None
  */
void MX_FREERTOS_Init(void) {
  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* USER CODE BEGIN RTOS_MUTEX */
  /* add mutexes, ... */
  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* add semaphores, ... */
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* Create the queue(s) */
  /* creation of Can_queue */
  Can_queueHandle = osMessageQueueNew (16, sizeof(Can_data_buff), &Can_queue_attributes);

  /* USER CODE BEGIN RTOS_QUEUES */
  /* add queues, ... */
  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* creation of Key_Task */
  Key_TaskHandle = osThreadNew(vKey_Task, NULL, &Key_Task_attributes);

  /* creation of Light_Task */
  Light_TaskHandle = osThreadNew(vLight_Task, NULL, &Light_Task_attributes);

  /* creation of Sensor_Task */
  Sensor_TaskHandle = osThreadNew(vSensor_Task, NULL, &Sensor_Task_attributes);

  /* creation of Can_Task */
  Can_TaskHandle = osThreadNew(vCan_Task, NULL, &Can_Task_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
  /* add threads, ... */
  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* add events, ... */
  /* USER CODE END RTOS_EVENTS */

}

/* USER CODE BEGIN Header_vKey_Task */
/**
  * @brief  Function implementing the Key_Task thread.
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_vKey_Task */
__weak void vKey_Task(void *argument)
{
  /* USER CODE BEGIN vKey_Task */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END vKey_Task */
}

/* USER CODE BEGIN Header_vLight_Task */
/**
* @brief Function implementing the Light_Task thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_vLight_Task */
__weak void vLight_Task(void *argument)
{
  /* USER CODE BEGIN vLight_Task */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END vLight_Task */
}

/* USER CODE BEGIN Header_vSensor_Task */
/**
* @brief Function implementing the Sensor_Task thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_vSensor_Task */
__weak void vSensor_Task(void *argument)
{
  /* USER CODE BEGIN vSensor_Task */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END vSensor_Task */
}

/* USER CODE BEGIN Header_vCan_Task */
/**
* @brief Function implementing the Can_Task thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_vCan_Task */
__weak void vCan_Task(void *argument)
{
  /* USER CODE BEGIN vCan_Task */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END vCan_Task */
}

/* Private application code --------------------------------------------------*/
/* USER CODE BEGIN Application */

/* USER CODE END Application */

