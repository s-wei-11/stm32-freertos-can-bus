#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "at24cxx.h"

/*
需求： 
    1、设备断电 后可以保证修改过的参数不丢失
    思路-> 数据变量进行存储至eeprom 
    
    其余存储 在任务文件中 通过消息通知来进行保存操作
*/
#define param_magic     (0x5A5BU)       //用于判断是否写过
                                        /* ★ 修改 2026-10：0x5A5A → 0x5A5B。
                                         *   原因：下面的结构体加了 node2_param[5]（温度滞回阈值），
                                         *   尺寸从 36 字节变成 38 字节。旧 EEPROM 里存的是旧布局，
                                         *   如果沿用老 magic，会读到最后两个字节 0xFFFF（= -1℃）。
                                         *   换 magic 等价于"旧数据作废一次"，上电自动写新默认值，
                                         *   代价是升级后第一次上电，所有参数回到默认值。 */

//这些全部是阈值 记忆参数 不是实时数据
typedef struct {
    uint16_t magic;
    int16_t  node1_cont_p[2];   /* 模式、灯光 */
    int16_t  node2_cont_p[3];   /* 模式、风扇、百叶窗 */
    int16_t  node1_param[7];    /* 温度上/下、湿度上/下、光照、无人超时、关灯延时 */
    int16_t  node2_param[6];    /* 温度一/二/三级阈值、二级/三级超时、温度滞回阈值 */
                                /* ★ 修改 2026-10：5 → 6，末尾追加"温度滞回阈值"。
                                 *   追加在末尾而不是插在中间，是为了让已经写死的
                                 *   node2_param[0..4] 下标全部保持不变。 */
} SysParam_t;                   /* 38 字节，全部是半字，没有填充 */

/* [5] 温度滞回阈值：语义上是 uint8_t（0~255，单位 ℃），下发时只占 1 个字节，
 * 在从节点 node2_threshold 结构体里对应 uint8_t hys_val。
 * 这里仍然用 int16_t 存，是因为菜单的 param_ptr 统一是 int16_t*（编辑器按半字读写）；
 * 打包成帧时再夹到 0~255，两边字节一一对应。 */


/*      node2 参数阈值      */
//节点模式
typedef enum
{
    node2_auto=0,   //自动模式Z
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


//实时数据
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



typedef struct {
    uint8_t  mode;          // 当前模式：自动 / 手动
    uint8_t  active_check;  // 检测教室当前是否有人 1有人/0没人

    uint8_t  alarm_level;   // 当前温湿度告警等级 (normal, lev1, lev2)
    uint8_t  alarm_factor;  // ★ 新增：对应故障原因 (位掩码)

    int8_t   current_tem;   // 实测温度
    int8_t   current_hem;   // 实测湿度

    uint16_t led_pwm;       // 最终输出给硬件的 PWM 占空比 (0~1000)
    uint16_t current_lux;   // 实测光照
} node1_total_state;


//用于节点一 故障码解析
#define ALARM_NONE       (0x00U)      // 0: 正常无异常
#define ALARM_TEM_HIGH   (1U << 0)    // bit0: 温度过高 (一级)
#define ALARM_TEM_LOW    (1U << 1)    // bit1: 温度过低 (一级)
#define ALARM_HUM_HIGH   (1U << 2)    // bit2: 湿度过高 (一级)
#define ALARM_HUM_LOW    (1U << 3)    // bit3: 湿度过低 (一级)
#define ALARM_TIMEOUT    (1U << 4)    // bit4: 手动开灯无人超时 (一级)
#define ALARM_TEM_CRIT   (1U << 5)    // bit5: 温度严重超标 (二级)
#define ALARM_HUM_CRIT   (1U << 6)    // bit6: 湿度严重超标 (二级)


extern node1_total_state node1_state;   //节点一数据
extern node2_total_state node2_state;   //节点二数据


/* RAM 里的工作副本：UI 改这个，保存时整条写 EEPROM */
extern SysParam_t g_param;

extern SysParam_t s_last_param; // 只用来做日志对比的 RAM 快照

extern eeprom_t eeprom_one;                    /* EEPROM 设备对象 */


bool param_init(SysParam_t * obj);      //初始化设备-并进行读取
bool param_read(SysParam_t * obj);      //读取操作
bool param_save(const SysParam_t * obj);    //保存操作（保存至e'e'prom）