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
#include <stdio.h>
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
/* Definitions for Cont_Task */
osThreadId_t Cont_TaskHandle;
const osThreadAttr_t Cont_Task_attributes = {
  .name = "Cont_Task",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for UI_Task */
osThreadId_t UI_TaskHandle;
const osThreadAttr_t UI_Task_attributes = {
  .name = "UI_Task",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityLow,
};
/* Definitions for Data_Task */
osThreadId_t Data_TaskHandle;
const osThreadAttr_t Data_Task_attributes = {
  .name = "Data_Task",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityLow,
};
/* Definitions for Process_Task */
osThreadId_t Process_TaskHandle;
const osThreadAttr_t Process_Task_attributes = {
  .name = "Process_Task",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityLow,
};
/* Definitions for Can_task */
osThreadId_t Can_taskHandle;
const osThreadAttr_t Can_task_attributes = {
  .name = "Can_task",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityLow,
};
/* Definitions for MonitorTask */
osThreadId_t MonitorTaskHandle;
const osThreadAttr_t MonitorTask_attributes = {
  .name = "MonitorTask",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for Ec11_Queue */
osMessageQueueId_t Ec11_QueueHandle;
const osMessageQueueAttr_t Ec11_Queue_attributes = {
  .name = "Ec11_Queue"
};
/* Definitions for Can_queue */
osMessageQueueId_t Can_queueHandle;
const osMessageQueueAttr_t Can_queue_attributes = {
  .name = "Can_queue"
};
/* Definitions for AlarmTimer */
osTimerId_t AlarmTimerHandle;
const osTimerAttr_t AlarmTimer_attributes = {
  .name = "AlarmTimer"
};

/* Private function prototypes -----------------------------------------------*/
/* USER CODE BEGIN FunctionPrototypes */

/* USER CODE END FunctionPrototypes */

void vCont_task(void *argument);
void vUI_task(void *argument);
void vData_task(void *argument);
void vProcess_task(void *argument);
void vCan_task(void *argument);
void vMonitorTask(void *argument);
void AlarmTimer_Callback(void *argument);

void MX_FREERTOS_Init(void); /* (MISRA C 2004 rule 8.1) */

/* Hook prototypes */
void vApplicationStackOverflowHook(xTaskHandle xTask, signed char *pcTaskName);

/* USER CODE BEGIN 4 */
void vApplicationStackOverflowHook(xTaskHandle xTask, signed char *pcTaskName)
{
   /* Run time stack overflow checking is performed if
   configCHECK_FOR_STACK_OVERFLOW is defined to 1 or 2. This hook function is
   called if a stack overflow is detected. */
   /* 一旦任务切换检测到栈溢出，内核会主动跳进这里 */
   /* 1. 先用 volatile 变量存下名字，方便仿真器直观查看 */
    volatile signed char *overflow_task = pcTaskName;
    (void)overflow_task;
    (void)xTask;          //这样是为了方便溢出串口无法工作 通过断点查看 
    printf("发生栈溢出！任务名: %s\r\n", pcTaskName);
    __disable_irq(); // 关全局中断，冻结案发现场
    while(1);        // 在这里打断点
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

  /* Create the timer(s) */
  /* creation of AlarmTimer */
  AlarmTimerHandle = osTimerNew(AlarmTimer_Callback, osTimerPeriodic, NULL, &AlarmTimer_attributes);

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* Create the queue(s) */
  /* creation of Ec11_Queue */
  Ec11_QueueHandle = osMessageQueueNew (32, sizeof(uint8_t), &Ec11_Queue_attributes);

  /* creation of Can_queue */
  Can_queueHandle = osMessageQueueNew (32, sizeof(Can_data), &Can_queue_attributes);

  /* USER CODE BEGIN RTOS_QUEUES */
  /* add queues, ... */
  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* creation of Cont_Task */
  Cont_TaskHandle = osThreadNew(vCont_task, NULL, &Cont_Task_attributes);

  /* creation of UI_Task */
  UI_TaskHandle = osThreadNew(vUI_task, NULL, &UI_Task_attributes);

  /* creation of Data_Task */
  Data_TaskHandle = osThreadNew(vData_task, NULL, &Data_Task_attributes);

  /* creation of Process_Task */
  Process_TaskHandle = osThreadNew(vProcess_task, NULL, &Process_Task_attributes);

  /* creation of Can_task */
  Can_taskHandle = osThreadNew(vCan_task, NULL, &Can_task_attributes);

  /* creation of MonitorTask */
  MonitorTaskHandle = osThreadNew(vMonitorTask, NULL, &MonitorTask_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
  /* add threads, ... */
  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* add events, ... */
  /* USER CODE END RTOS_EVENTS */

}

/* USER CODE BEGIN Header_vCont_task */
/**
  * @brief  Function implementing the Cont_Task thread.
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_vCont_task */
__weak void vCont_task(void *argument)
{
  /* USER CODE BEGIN vCont_task */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END vCont_task */
}

/* USER CODE BEGIN Header_vUI_task */
/**
* @brief Function implementing the UI_Task thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_vUI_task */
__weak void vUI_task(void *argument)
{
  /* USER CODE BEGIN vUI_task */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END vUI_task */
}

/* USER CODE BEGIN Header_vData_task */
/**
* @brief Function implementing the Data_Task thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_vData_task */
__weak void vData_task(void *argument)
{
  /* USER CODE BEGIN vData_task */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END vData_task */
}

/* USER CODE BEGIN Header_vProcess_task */
/**
* @brief Function implementing the Process_Task thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_vProcess_task */
__weak void vProcess_task(void *argument)
{
  /* USER CODE BEGIN vProcess_task */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END vProcess_task */
}

/* USER CODE BEGIN Header_vCan_task */
/**
* @brief Function implementing the Can_task thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_vCan_task */
__weak void vCan_task(void *argument)
{
  /* USER CODE BEGIN vCan_task */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END vCan_task */
}

/* USER CODE BEGIN Header_vMonitorTask */
/**
* @brief Function implementing the MonitorTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_vMonitorTask */
__weak void vMonitorTask(void *argument)
{
  /* USER CODE BEGIN vMonitorTask */
  /* Infinite loop */
  for(;;)
  {
    osDelay(1);
  }
  /* USER CODE END vMonitorTask */
}

/* AlarmTimer_Callback function */
__weak void AlarmTimer_Callback(void *argument)
{
  /* USER CODE BEGIN AlarmTimer_Callback */

  /* USER CODE END AlarmTimer_Callback */
}

/* Private application code --------------------------------------------------*/
/* USER CODE BEGIN Application */

/* USER CODE END Application */

