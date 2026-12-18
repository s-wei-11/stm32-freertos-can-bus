#pragma once
#include "main.h"
#include <stdint.h>
#include <stdbool.h>

/*
    日志模块：
    1、RAM 里保留最近 30 条完整记录，供 LCD 显示；
    2、每条记录同时通过队列交给低优先级的 SD 任务写 CSV；
    3、LCD 只读，不删除；SD 任务只消费队列里的副本。
*/

#define LOG_NUM  (30U)   // 环形缓冲里最多保留 30 条

// 1. 事件类型枚举（注意是 enum，不是 struct）
typedef enum {
    LOG_NORMAL = 0,      // 正常状态
    LOG_EV_ALARM = 1,    // 异常发生/升级
    LOG_EV_RECOVER,      // 恢复正常
    LOG_EV_ACK,          // 人工长按确认
    LOG_EV_CMD,          // 下发指令
} log_ev_t;

// 2. 单条日志记录结构体（每条记录就是环形缓冲区里的“一个元素”）
typedef struct {
    uint8_t year, mon, day, hour, min, sec; // 6 字节
    uint8_t node;     // 0=主机 1=节点1 2=节点2
    uint8_t ev;       // 事件类型 (存 log_ev_t 的值)
    uint8_t level;    // 3=异常 4=紧急
    uint8_t reason;   // 报警时：故障码/等级；下发时：参数下标 i (0~6)
    uint8_t op;       // 下发操作码 (1=参数 2=控制)
    uint8_t _pad;     // 显式对齐占位
    int16_t old_val;  // 下发时：修改前的数值
    int16_t value;    // 下发时：修改后的数值
} log_rec_t;          // 总计 16 字节（30 条一共 480 字节）

// 3. 环形缓冲区管理结构体（装的是 30 个 log_rec_t 结构体）
typedef struct {
    volatile uint16_t p_head;       // 下一个写入位置
    volatile uint16_t count;        // 实际有效条数 0~LOG_NUM
    log_rec_t         buf[LOG_NUM]; // 环形仓库
} log_buff_t;

// 4. 接口声明
void log_buff_init(log_buff_t *obj);                        // 初始化环形缓冲（任务启动前调用）
void log_sd_init(void);                                     // 创建 SD 日志队列（任务启动前调用）
bool log_buff_save(log_buff_t *obj, const log_rec_t *item); // 写一条记录到 RAM，并发一份给 SD 队列
bool log_buff_get(const log_buff_t *obj, uint16_t idx, log_rec_t *out); // idx=0 是最新
uint16_t log_buff_count(const log_buff_t *obj);             // 当前有效条数
uint16_t log_buff_head(const log_buff_t *obj);              // 下一个写入位置（用于判断是否有新日志）
bool log_sd_read(log_rec_t *item, uint32_t timeout_ms);     // SD 任务取一条待写日志

// 格式化辅助函数（只在显示/写文件时调用，不保存文本）
void log_format_short(const log_rec_t *rec, char *out, uint16_t size);    // LCD 列表行
void log_format_detail(const log_rec_t *rec, char lines[5][24]);          // LCD 详情 5 行
void log_format_csv(const log_rec_t *rec, char *out, uint16_t size);      // SD 卡中文详细 CSV（SD 任务专用）

extern log_buff_t log_buff_one;    // buff 对象
