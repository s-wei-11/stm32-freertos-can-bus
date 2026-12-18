#include "function.h"

#include "FreeRTOS.h"
#include "queue.h"
#include "task.h"

#include "cmsis_os.h"

#include "ecode.h"
#include "lcdxx_driver.h"
#include "portmacro.h"
#include "projdefs.h"
#include "stm32f407xx.h"
#include "stm32f4xx_hal_gpio.h"
#include "stm32f4xx_hal_tim.h"
#include "tim.h"
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/cdefs.h>

#include "key.h"
#include "delay.h"
#include "node_param.h"
#include "log.h"

SemaphoreHandle_t uart_mux=NULL;    //建立句柄变量
void uartmux_init()
{
    if (uart_mux==NULL) {
        uart_mux = xSemaphoreCreateMutex(); //建锁
    }
}

void s_printf(const char * format,...)
{
    if(xSemaphoreTake(uart_mux, portMAX_DELAY)==pdTRUE) //一直等待取锁
    {
        va_list arg;    //定义句柄
        va_start(arg, format);
        vprintf(format, arg);
        va_end(arg);
      //  fflush(stdout);
        xSemaphoreGive(uart_mux);       //还锁
    }
    
}

//配合spi的DMA中断
void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *hspi)
{
  if(hspi->Instance==SPI2)
  {
     lcd_dma_tx_cplt_handler();
 
  }
}



//spi回调函数
uint8_t spi_callback(void *spix_t,uint8_t data)
{
/*   uint8_t rx;
    SPI_HandleTypeDef * spi_obj = (SPI_HandleTypeDef *)spix_t;  //声明类型
    HAL_SPI_TransmitReceive(spi_obj,&data,&rx,1,100);
    return rx; */

    SPI_HandleTypeDef *spi_obj = (SPI_HandleTypeDef *)spix_t;
    SPI_TypeDef *spi = spi_obj->Instance;
    
    // 0. 确保 SPI 模块已使能（防止未开启）
    __HAL_SPI_ENABLE(spi_obj);

    // 1. 等待上一次发送缓冲区为空 (TXE 标志位置 1)
    while (!(spi->SR & SPI_SR_TXE));

    // 2. 向数据寄存器写入 1 字节
    *(volatile uint8_t *)&spi->DR = data;

    // 3. 关键修复：必须等待 SPI 硬件将该字节完全移位发送完毕 (BSY 变为 0)
    while (spi->SR & SPI_SR_BSY);

    return 0;
}

/**
 * @brief EC11回调函数 做业务处理
 * 
 * @param dev   传入对象
 * @param event 具体事件
 * @note  配合消息队列
 */
void ecode_trigger(ecode_dev * dev,ecode_state event)
{
    BaseType_t TaskWoken=pdFALSE;   
    /*业务处理*/
    extern osMessageQueueId_t Ec11_QueueHandle;
    switch (event) 
    {
        case cw:     //顺时针
         HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_12);
            xQueueSendFromISR(Ec11_QueueHandle , &event, &TaskWoken);
        break;

        case ccw:     //逆时针
         HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_12);
            xQueueSendFromISR(Ec11_QueueHandle , &event, &TaskWoken);
        break;

        case long_press:     //长按
         //   HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_12);
            xQueueSendFromISR(Ec11_QueueHandle , &event, &TaskWoken);
        break;

        case single_click:     //单击 
            HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_12);
            xQueueSendFromISR(Ec11_QueueHandle , &event, &TaskWoken);
        break;
        case double_click:     //双击 
            HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_12);
            xQueueSendFromISR(Ec11_QueueHandle , &event, &TaskWoken);
        break;
    }
    if(event == cw || event == ccw || event == long_press || event == single_click || event == double_click)
    {
        extern osThreadId_t Process_TaskHandle;
        xTaskNotifyFromISR(Process_TaskHandle, ec11_event_notify, eSetBits, &TaskWoken);
    }

    portYIELD_FROM_ISR(TaskWoken);
}



void key_trigger(key_t *dev,key_state event)
{
    switch (event)
    {
        case key_single_click:
             HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_8);
        ;break;
        case key_double_click:
        
        ;break;
        case key_triple_click:
        
        ;break;
        case key_long_press:
             HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_8);
        ;break;
    }
}

key_t key[4]={
    {GPIOD, GPIO_PIN_4,NULL,1,1},    //这里绑定了GPIOD4 为按键1
    {GPIOD, GPIO_PIN_5,NULL,1,1},
    {GPIOD, GPIO_PIN_6,NULL,1,1},
    {GPIOD, GPIO_PIN_7,NULL,1,1}
};


lcdxx_dev st7735_one;
ecode_dev ecode_one;    //定义编码器对象
ds1302_t ds1302_one;  //定义ds1302对象

void frtos_app_init()
{
    //开启DWT延时
    dwt_init();
    //关闭行缓冲
    setvbuf(stdout, NULL, _IONBF, 0); // _IONBF 表示无缓冲 (No Buffer)

    uartmux_init();     //初始化互斥锁

    //初始化屏幕
    lcdxx_dev_init(&st7735_one, &hspi2, spi_callback,
                   128, 160, 132, 162, 2, 1,
                   GPIOD, GPIO_PIN_10,   // RES
                   GPIOD, GPIO_PIN_9,    // DC
                   GPIOB, GPIO_PIN_12,   // CS
                   GPIOD, GPIO_PIN_8);   // BLK
    st7735_init(&st7735_one);
    lcdxx_fill(&st7735_one, WHITE);   //刷黑
    lcdxx_display_con(&st7735_one,display_90);  //横屏

   


    //初始化ecode-旋转编码器
    ecode_init(&ecode_one, GPIOE, GPIO_PIN_4, GPIOE, GPIO_PIN_5, GPIOE, GPIO_PIN_6);
    //为ecode对象绑定回调函数
    register_ecode_callback(&ecode_one, ecode_trigger);

    HAL_TIM_Base_Start_IT(&htim6);  //开启中断

    //给按键1绑定回调函数 
    key_attach_callback(&key[0],key_trigger);

    //初始化ds1302
    Ds1302_init(&ds1302_one,GPIOA,GPIO_PIN_4,GPIOA,GPIO_PIN_5,GPIOA,GPIO_PIN_6);

    //初始化eeprom - 存储参数等
    param_init(&g_param);
    s_last_param = g_param; //留一份修改前记录

    //日志：任务启动前初始化环形缓冲和 SD 队列
    log_buff_init(&log_buff_one);
    log_sd_init();


}

typedef enum
{
    /*-------------     一级目录    -------------------*/
    page_main_status = 0,   //系统状态界面
    page_node_select,       //节点选择界面
    page_log_record,        //日志记录

    /*-------------     二级目录    -------------------*/
    page_node1_detail,      //节点一详情
    page_node2_detail,      //节点二详情
    page_node1_param,       //节点一参数
    page_noede2_param,      //节点二参数
    page_log_abnormal,      //节点异常记录

    /*-------------     三级目录    -------------------*/
    page_node1_control,     //节点一控制界面
    page_node2_control,     //节点二控制界面
    page_node1_param_setting,   //节点一参数设置
    page_node2_param_setting    //节点二参数设置
    
}lcd_page_t;


char lcd_label[7][32] = {0};

void U_display(lcdxx_dev *dev)
{
    sprintf(lcd_label[0], "系统状态  %02d:%02d:%02d",ds1302_one.time_data.hour,ds1302_one.time_data.min,ds1302_one.time_data.sec);
    /*————————————————————————— strat ———————————————————————————————————*/
    sprintf(lcd_label[1], "Node1:正常");
    sprintf(lcd_label[2], "tem:27.4c hem:61%%");
    sprintf(lcd_label[3], "Node2:正常");
    sprintf(lcd_label[4], "tem:42.1c fan:0%%");
    sprintf(lcd_label[5], "CAN:正常");
    /*————————————————————————— end ———————————————————————————————————*/
    sprintf(lcd_label[6], "系统状态 节点 日志");

    // 绘制外边框（向内收缩2像素，确保肉眼完整可见）
    // 顶横线 & 底横线
    lcdxx_draw_line(dev, 2, 157, 2,   2,   BLUE);
    lcdxx_draw_line(dev, 2, 157, 125, 125, BLUE);
    // 左竖线 & 右竖线
    lcdxx_draw_line(dev, 2,   2,   2, 125, BLUE);
    lcdxx_draw_line(dev, 157, 157, 2, 125, BLUE);
    // 3. 绘制区域分割横线
    lcdxx_draw_line(dev, 3, 156, 21,  21,  BLUE); // 顶部分割线 (Y=21)
    lcdxx_draw_line(dev, 3, 156, 106, 106, BLUE); // 底部分割线 (Y=106)
    // 4. 文字渲染（X从6开始，距离左边框留4px间隙，文字右侧也不会碰右边框）
    // 顶栏 (Y=4)
    lcdxx_show_text(dev, 6, 4, lcd_label[0], BLACK, WHITE);

    // 中间 5 行数据 (Y = 24, 40, 56, 72, 88)
    for (uint8_t i = 1; i <= 5; i++) {
        uint8_t y = 24 + (i - 1) * 16;
        lcdxx_show_text(dev, 6, y, lcd_label[i], BLACK, WHITE);
    }
    // 底栏菜单 (Y=108)
    lcdxx_show_text(dev, 6, 108, lcd_label[6], BLACK, WHITE);

}