#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <sys/cdefs.h>
#include "ds18b20.h"
#include "FreeRTOS.h"
#include "cmsis_os2.h"
#include "task.h"
#include "semphr.h"
#include "stdarg.h"


//放到eeprom里面去 第一次肯定没有 第二读到55aa说明里面设定过了
#define NODE2_MAGIC_NUM  0x55AA  // EEPROM 初始化有效标记 



//节点模式
typedef enum
{
    node2_auto=0,   //自动模式
    node2_manual    //手动模式
}node_mode_t;

//温度各个状态
typedef enum 
{
    temp_normal=0,           //温度正常
    temp_high_lev1,
    temp_high_lev2,
    temp_high_lev3,   //三级高温
    temp_abnormal       //温度异常
}temp_state;


//存于AT24C02
typedef struct{
    uint16_t magic_num; //校验值 用来判定eeprom是否设定过阈值
    //参数阈值
    uint8_t temp_lev1_thresh;
    uint8_t temp_lev2_thresh;
    uint8_t temp_lev3_thresh;

    //状态超时驻留
    uint8_t timeout_lev2_min;    //2级温度持续不下降时间
    uint8_t timeout_lev3_min;    //3级时间      分钟为单位

    //滞回阈值 触发点不变 — 解除点回差
    uint8_t hys_val;    //温度滞回阈值
}__attribute__((packed)) node2_threshold;   //字节不留空隙

/* ★ 修改 2026-10：锁死"参数结构体 = 8 字节 = 主节点 0x121 帧长"这条约定。
 *   主节点那边是 2 字节 magic + 6 个 uint8 一次发完（正好 CAN 单帧上限），
 *   这边收到后整条 memcpy 进这个结构体再写 EEPROM，两边必须逐字节对齐。
 *   以后谁往结构体里加字段，这里直接编译失败 —— 比联调时发现"参数只下来一半"好查得多。 */
_Static_assert(sizeof(node2_threshold) == 8U,
               "node2_threshold 必须是 8 字节: 2B magic + 6B 参数，与主节点 0x121 帧一一对应");



//填充需要传出的数据
typedef struct
{
    uint16_t current_temp; //当前温度   温度放大10倍
    uint8_t     rain_state;       //雨水状态

    node_mode_t work_mode;  //工作状态
    temp_state  temp_level; //温度等级

    uint8_t louver_target_percent;  //步进电机 目标角度
    uint8_t louver_current_percent; //步进电机 当前角度
    uint8_t fan_pwm_precent;    //风扇占空比状况

}node2_total_state;

//逻辑判断 从

extern volatile node2_total_state node2_state; //定义总状态对象              
extern volatile node2_threshold   threshold_one; //at24c02阈值存储对象



void node2_device_init();           //设备初始化
void node2_apply_outputs(void);     //设备（电机步进电机状态更新）
void node2_state_update(volatile node2_total_state * dev);   //温度状态更新


// 电机任务事件通知掩码（Bit 0: 紧急打断并强制归零关窗）
#define MOTOR_SIG_ABORT_TO_ZERO   (1UL << 0)            //表示有雨 事件通知值
#define MOTOR_SIG_START_MOVE      (1UL << 1)            // Bit 1: 目标开度更新，唤醒电机干活


void Stepper_Louver_Control(volatile node2_total_state *obj); //步进电机控制执行
void Stepper_Zero_Calibrate(void);  //步进电机初始化
void get_temp(volatile node2_total_state * dev,Ds18bxx_t * ds18b20_t);



void sys_log_init();
void safe_printf(const char *format, ...);

