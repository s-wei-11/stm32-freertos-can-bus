#pragma once

#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"

#include "cmsis_os2.h"

#include "dht11.h"
#include <stdint.h>
#include <string.h>
#include "Delay.h"
#include "bh1750.h"
#include "dht11.h"
#include "PID.h"
#include "tim.h"
#include "key.h"

#include "at24cxx.h"


#define threshold_magic (0x55aa)
// #define total_state_magic (0x5a5a)

typedef enum{
    node1_auto = 0,     //自动模式
    node1_manual ,      //手动模式
}node1_mode;


// #define tem_high_lev2 (0x01)
// #define hem_high_lev2 (0x01<<1)     //

typedef enum{
    normal = 0,
    abnormal_lev1,      //一级异常 - can异常        //节点二为3
    abnormal_lev2,      //二级异常 - can紧急    //温湿度大于 上限值10以上
}abnormal_state;



/* 建议完善后的 node1_total_state */
typedef struct {


    node1_mode      mode;           // 当前模式：自动 / 手动 (使用枚举类型更安全)
    uint8_t         active_check;   //检测教室当前是否有人  1有人/0没人

    abnormal_state  alarm_level;    // ★ 补充：当前温湿度告警等级 (normal, lev1, lev2) 
    uint8_t        alarm_factor;      //对应故障原因
    
    int8_t         current_tem;    // 实测温度 (DHT11 整数部分 uint8 即可)
    int8_t         current_hem;    // 实测湿度 (建议未来更名为 current_hum)

    uint16_t        led_pwm;        // 最终输出给硬件的 PWM 占空比 (0~1000) 

    uint16_t        current_lux;    // 实测光照
    


}node1_total_state;         //【只要显示当前的所有状态就可以了】


typedef struct {
    /* 1. 环境温湿度门限 */

    int8_t  tem_max;       // 超温报警上限 (℃)
    int8_t  tem_min;       // 低温预警下限 (℃，无需求可默认填 0)

    int8_t  hem_max;       // 高湿报警上限 (%RH)
    int8_t  hem_min;       // 低湿预警下限 (%RH，无需求可默认填 0)      

    /* 2. 控制与节能门限 */
    uint16_t target_lux;       // 自然光充足上限 (例如 500 Lux，大于此值不补光) - 与
    uint8_t  time_out_min;       // 手动无人超时分钟数 (1~255 分钟完全够用)
    uint8_t  auto_time_delay;   //自动延时关灯

    uint16_t magic; //0x55aa
    
}__attribute__((packed))node1_threshold;        


//uart-输出
void safe_printf(const char *format,...);   

//互斥锁初始化
void sys_mutex_init();

//初始化-设备
void app_init();

//节点1 模式-阈值 初始化
void node1_state_init(node1_total_state * dev,node1_threshold *obj);

//led控制
void ctrl_led(node1_total_state * dev);


//增加了互斥锁的 读写
bool safe_eeprom_write(eeprom_t *dev, uint16_t write_position, const uint8_t *p_buf, uint16_t len);
bool safe_eeprom_read(eeprom_t *dev, uint16_t read_position, uint8_t *p_buf, uint16_t len);


//中断1ms一次

extern node1_threshold node1_param_threshold;   //全局参数阈值
extern node1_total_state node1_state;  //⭐全局状态 



//设备对象
extern eeprom_t eeprom_one;
extern BH1750_t bh1750_one;
extern DHT11_t dht11_one;
extern pid_t lux_ctrl;

extern QueueHandle_t key_queue;    //消息队列句柄

extern key_t key[1];    //按键对象


#define notify_someone_here (1ul<<0)  //活动检测-通知有人

