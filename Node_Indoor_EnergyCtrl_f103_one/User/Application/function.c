#include "function.h"

#include "PID.h"
#include "at24cxx.h"
#include "bh1750.h"
#include "can.h"

#include "i2c.h"
#include "tim.h"
#include "can_app.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>



eeprom_t eeprom_one;
BH1750_t bh1750_one;
DHT11_t dht11_one;
pid_t lux_ctrl;

node1_total_state node1_state;  //⭐全局状态
node1_threshold node1_param_threshold ; //全局参数阈值


// 统一指定出厂默认阈值
static const node1_threshold default_threshold = {
    .tem_max      = 35,
    .tem_min      = 10,
    .hem_max      = 75,
    .hem_min      = 30,
    .target_lux   = 300,  // 自动补光目标值
    .time_out_min = 5,    // 手动无人超时分钟
    .auto_time_delay = 1,     // 无人 1 分钟后关灯
    .magic        = threshold_magic,
    
};


//定义按键对象并绑定回调函数
void key_callback_handle(key_t * dev,key_events event);
key_t key[1]={{GPIOB,GPIO_PIN_15,key_callback_handle,1,1}};

SemaphoreHandle_t uart_mutex = NULL;   //uart锁
SemaphoreHandle_t i2c_mutex = NULL;    //i2c锁
QueueHandle_t key_queue = NULL;    //构建消息队列句柄

void sys_mutex_init()
{
    if(uart_mutex == NULL)
    {
        uart_mutex = xSemaphoreCreateMutex();
    }
    if(i2c_mutex == NULL)
    {
        i2c_mutex = xSemaphoreCreateMutex();
    }
    if(key_queue == NULL)
    {
        key_queue = xQueueCreate(16, sizeof(uint8_t));  //创建消息队列
    }
}

void safe_printf(const char *format,...)
{
    if(xSemaphoreTake(uart_mutex, portMAX_DELAY) == pdTRUE )
    {
        va_list arg;    //定义句柄寻址
        va_start(arg, format);  //锚定地址
        vprintf(format, arg);   //vprintf就是用来接收 va—list变量的
        va_end(arg); //释放
        xSemaphoreGive(uart_mutex);//还锁
    }
}

/**
 * @brief 线程安全的 EEPROM 写入接口
 * @param dev 目标 EEPROM 设备句柄
 * @param write_position 写入起始地址
 * @param p_buf 待写入数据指针
 * @param len 写入字节长度
 * @return true 写入成功，false 参数异常/获取锁失败/写入硬件失败
 */
bool safe_eeprom_write(eeprom_t *dev, uint16_t write_position, const uint8_t *p_buf, uint16_t len)
{
    if (dev == NULL || p_buf == NULL || len == 0 || i2c_mutex == NULL) {
        return false;
    }

    bool status = false;

    if (xSemaphoreTake(i2c_mutex, portMAX_DELAY) == pdTRUE)
    {
        // 调用底层真实物理写入（包含跨页写入与内部写周期等待）
        status = eeprom_write(dev, write_position, p_buf, len);

        xSemaphoreGive(i2c_mutex);
    }

    return status;
}


/**
 * @brief 线程安全的 EEPROM 读取接口
 * @param dev 目标 EEPROM 设备句柄
 * @param read_position 读取起始地址
 * @param p_buf 接收缓冲区指针
 * @param len 读取字节长度
 * @return true 读取成功，false 参数异常/获取锁失败/读取硬件失败
 */
bool safe_eeprom_read(eeprom_t *dev, uint16_t read_position, uint8_t *p_buf, uint16_t len)
{
    if (dev == NULL || p_buf == NULL || len == 0 || i2c_mutex == NULL) {
        return false;
    }

    bool status = false;

    if (xSemaphoreTake(i2c_mutex, portMAX_DELAY) == pdTRUE)
    {
        // 调用底层真实物理连续读取
        status = eeprom_read(dev, read_position, p_buf, len);

        xSemaphoreGive(i2c_mutex);
    }

    return status;
}



void app_init()
{
    //关闭行缓冲
    setvbuf(stdout,NULL,_IONBF,0);
    
    //初始化dwt
    DWT_init();



    
    //can初始化
    Can_Init(&hcan);
    //初始化温湿度采集
    DHT11_Init(&dht11_one,GPIOB,GPIO_PIN_9);

    //初始化bh1750对象
    BH1750_init(&bh1750_one, GPIOB,GPIO_PIN_10,GPIOB,GPIO_PIN_11);

    //eeprom初始化
    eeprom_init(&eeprom_one, &hi2c2, 0xa0, 8, 256);

    


    //初始化-光线pid
    PID_Init(&lux_ctrl, 0.8, 0.5, 0, 1000, 0, 500, 1000, 0);
    
    //开启光线采集
    BH1750_Start_Continuous();

    //开启定时中断
    HAL_TIM_Base_Start_IT(&htim3);
    //开启pwm
    HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_2);
    TIM3->CCR2=0;


        //node1状态初始化(放最后)
    node1_state_init(&node1_state,&node1_param_threshold);
}

//运行在中断上下文

void key_callback_handle(key_t * dev,key_events event)
{
    BaseType_t TaskWoken = pdFALSE;
    switch (event) 
    {
        case single_click:
            HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_14);
            xQueueSendFromISR(key_queue,&event,&TaskWoken);
        break;
        case long_press:
            HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_15);
            xQueueSendFromISR(key_queue,&event,&TaskWoken);
        break;
    }
    portYIELD_FROM_ISR(TaskWoken);
}



/**
 * @brief 初始化设备一的实时运行状态(dev)与阈值配置(obj)
 * @param dev 系统实时运行状态指针
 * @param obj 阈值参数指针
 * @return bool true: 参数成功加载或自愈回写成功; false: 硬件严重故障/指针空
 */
void node1_state_init(node1_total_state *dev, node1_threshold *obj)
{

    /* 1. 初始化实时运行状态 (dev) */
    memset(dev, 0, sizeof(node1_total_state));
    dev->mode        = node1_auto;  // 默认自动补光
    dev->alarm_level = normal;      // 初始安全等级正常
    dev->led_pwm     = 0;           // 开机默认关灯
    dev->active_check = 0;          //初始默认没有人

    node1_threshold temporary_data;
    bool read_ok = safe_eeprom_read(&eeprom_one, 0, (uint8_t *)&temporary_data, sizeof(node1_threshold));

// 如果首次读取失败（如上次掉电导致从机拉死 SDA），先恢复总线再给一次重读机会！
    if (!read_ok) 
    {
        I2C2_Recovery(); 
        read_ok = safe_eeprom_read(&eeprom_one, 0, (uint8_t *)&temporary_data, sizeof(node1_threshold));
    }

    if (read_ok) 
    {
        if (temporary_data.magic == threshold_magic) 
        {
            /* 情况 A：读取成功 + Magic 匹配（正常开机） */
            *obj = temporary_data;
        } 
        else 
        {
            /* 情况 B：读取成功 + Magic 不匹配（新芯片首次上电） */
            *obj = default_threshold;
            // I2C 通信是正常的，把默认参数写进去完成首次格式化
            safe_eeprom_write(&eeprom_one, 0, (const uint8_t *)obj, sizeof(node1_threshold));
        }
    } 
    else 
    {
        /* 情况 C：恢复总线后依然读取失败（EEPROM 芯片虚焊或物理损坏） */
        // 必须在 RAM 中强制加载默认参数保底，确保单片机后续控制逻辑不崩溃！
        *obj = default_threshold;
        
        // 注意：此时 I2C 硬件已彻底不通，无需再调 safe_eeprom_write 浪费时间阻塞等待
    }
}

void ctrl_led(node1_total_state * dev)
{
    //无论是否手动模式都需要更新
    if(xSemaphoreTake(i2c_mutex,portMAX_DELAY)==pdTRUE)//等待拿锁
    {
        if(BH1750_Read_Continuous(&bh1750_one)== true) 
        {   
            node1_state.current_lux = bh1750_one.lux_value; //赋值
        }
        else {
            I2C2_Recovery();    //重置iic时钟线
        }
        xSemaphoreGive(i2c_mutex);  //还锁
    }
}



/* 原来这里用 EXTI + xTaskNotifyFromISR 通知"有人"。
 * 换成 LD2410D 后 OUT 是电平信号，改由 vLight_Task 每 200ms 轮询引脚，
 * 外部中断不再使用（PA1 已从 CubeMX 移除，PB1 配成普通输入）。 */
