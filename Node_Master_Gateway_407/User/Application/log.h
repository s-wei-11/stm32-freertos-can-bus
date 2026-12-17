#pragma once
#include "main.h"
#include <stdint.h>
#include <stdbool.h>


/*
    1、2026:12:25-20:34
       N1 tem|hem|tim
    2、2026:12:25-20:34
       N1 tem_high

*/

#define LOG_NUM  (31U)   // 最多存 31 条日志（实际可用 30 条，留 1 格判满）

// 1. 事件类型枚举（注意是 enum，不是 struct）
typedef enum {
    LOG_NORMAL = 0, //  正常状态
    LOG_EV_ALARM = 1,    // 异常发生/升级
    LOG_EV_RECOVER,      // 恢复正常
    LOG_EV_ACK,          // 人工长按确认
    LOG_EV_CMD,          // 下发指令
} log_ev_t;





// 2. 单条日志记录结构体（每条记录就是环形缓冲区里的“一个元素”）
typedef struct {
    uint8_t  year, mon, day, hour, min, sec;
    uint8_t  node;       // 0=主机 1=节点1 2=节点2
    uint8_t  ev;         // 事件类型 (存 log_ev_t 的值)         //通过这里判断是否要存数值
    uint8_t  level;      // 3=异常 4=紧急
    uint8_t  reason;     // 节点1故障位掩码 / 节点2等级
    uint8_t  op;         // 下发操作码 (1=参数 2=控制)
    int16_t  value;      // 预留参数值
} log_rec_t;




// 3. 环形缓冲区管理结构体（里面装的是 30 个 log_rec_t 结构体）
typedef struct {
    volatile uint16_t p_head;       // 写下标（生产者）
    volatile uint16_t t_tail;       // 读下标（消费者）
    log_rec_t         buf[LOG_NUM]; // ★ 核心：数组元素直接是结构体，不是单字节！
   // char log_show[LOG_NUM][18];  //30条 一行18个字符
} log_buff_t;



// 4. 接口声明
void log_buff_init(log_buff_t *obj);
bool log_buff_save(log_buff_t *obj, const log_rec_t *item);
bool log_buff_pop(log_buff_t *obj, log_rec_t *item);




extern log_ev_t log_event; //全局log_event事件 
extern log_buff_t log_buff_one;    //buff对象

/*

全局唯一对象：g_log_rb (类型为 log_buff_t)
├── p_head : 3   (生产指针：下一个写进 buf[3])
├── t_tail : 0   (消费指针：下一个从 buf[0] 读)
└── buf[30]      (真正的环形仓库：里面躺着 30 条 log_rec_t)
     ├── buf[0] : {20:30, N1, 报警, ...}  <-- t_tail 指向这里
     ├── buf[1] : {20:31, 主机, 确认, ...}
     ├── buf[2] : {20:32, N1, 下发参数, ...}
     ├── buf[3] : [空位]                  <-- p_head 指向这里
     └── ...


*/