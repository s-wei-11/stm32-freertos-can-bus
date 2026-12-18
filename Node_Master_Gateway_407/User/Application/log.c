#include "log.h"
#include "node_param.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include <stdio.h>
#include <string.h>

#define LOG_SD_QUEUE_LEN  (16U)

_Static_assert(sizeof(log_rec_t) == 16U, "log_rec_t 必须是 16 字节");

log_buff_t log_buff_one;    // 全局环形缓冲对象

static QueueHandle_t s_log_sd_queue = NULL;    // SD 日志队列

/* SD 专用中文说明缓冲。只有一个 SD 写任务使用它，LCD 不读取这段文本。 */
static char s_csv_detail[256];

/* ---- 一些给显示/CSV 用的小名字表 ---- */

static const char *log_node_name(uint8_t node)
{
    if (node == 1U) return "N1";
    if (node == 2U) return "N2";
    return "Host";
}

typedef struct {
    uint8_t     mask;
    const char *short_name;   // LCD 用缩写
    const char *detail_name;  // SD 卡中文详细说明
} log_n1_fault_t;

static const log_n1_fault_t s_n1_faults[] = {
    {ALARM_TEM_CRIT, "Temp Crit", "温度严重超标"},
    {ALARM_HUM_CRIT, "Hum Crit",  "湿度严重超标"},
    {ALARM_TEM_HIGH, "Temp High", "温度高于上限"},
    {ALARM_TEM_LOW,  "Temp Low",  "温度低于下限"},
    {ALARM_HUM_HIGH, "Hum High",  "湿度高于上限"},
    {ALARM_HUM_LOW,  "Hum Low",   "湿度低于下限"},
    {ALARM_TIMEOUT,  "Timeout",   "手动开灯无人超时"},
};

#define LOG_N1_FAULT_NUM (7U)
_Static_assert(sizeof(s_n1_faults) / sizeof(s_n1_faults[0]) == LOG_N1_FAULT_NUM,
               "node1 fault table mismatch");

/* 节点1的故障位掩码 -> 数量、主因、全部原因（原始位掩码仍保存在 reason 里） */
static uint8_t log_n1_fault_count(uint8_t reason)
{
    uint8_t count = 0U;

    for (uint8_t i = 0U; i < LOG_N1_FAULT_NUM; i++) {
        if ((reason & s_n1_faults[i].mask) != 0U) {
            count++;
        }
    }
    return count;
}

static const char *log_n1_alarm_text(uint8_t reason)
{
    for (uint8_t i = 0U; i < LOG_N1_FAULT_NUM; i++) {
        if ((reason & s_n1_faults[i].mask) != 0U) {
            return s_n1_faults[i].short_name;
        }
    }
    return "Alarm";
}

/* Node2 的温度状态：0=normal，1/2/3=高温一/二/三级，4=异常(冷却异常) */
static const char *log_n2_temp_state(uint8_t level)
{
    switch (level) {
        case 0U: return "Normal";
        case 1U: return "L1";
        case 2U: return "L2";
        case 3U: return "L3";
        case 4U: return "Abnormal";
        default: return "Unknown";
    }
}

static const char *log_n2_alarm_text(uint8_t level)
{
    return (level >= 4U) ? "Cool Err" : "Temp High";
}

/* 下发参数/控制项的名字，按菜单顺序 */
static const char *log_param_name(uint8_t node, uint8_t op, uint8_t idx)
{
    static const char * const n1_param[7] = {
        "Temp Hi", "Temp Lo", "Hum Hi", "Hum Lo",
        "Lux Tgt", "Timeout", "Off Dly"
    };
    static const char * const n1_ctrl[2] = {
        "Mode", "Light"
    };
    static const char * const n2_param[6] = {
        "Temp L1", "Temp L2", "Temp L3",
        "Tmo L2", "Tmo L3", "Hyst"
    };
    static const char * const n2_ctrl[3] = {
        "Mode", "Fan", "Blind"
    };

    if (node == 1U && op == 1U && idx < 7U) return n1_param[idx];
    if (node == 1U && op == 2U && idx < 2U) return n1_ctrl[idx];
    if (node == 2U && op == 1U && idx < 6U) return n2_param[idx];
    if (node == 2U && op == 2U && idx < 3U) return n2_ctrl[idx];
    return "Unknown";
}

/* ---- SD 卡专用中文说明 ---- */

static const char *log_node_cn(uint8_t node)
{
    if (node == 1U) return "节点1";
    if (node == 2U) return "节点2";
    return "主机";
}

static const char *log_event_cn(uint8_t ev)
{
    switch (ev) {
        case LOG_EV_ALARM:   return "异常";
        case LOG_EV_RECOVER: return "恢复";
        case LOG_EV_ACK:     return "人工确认";
        case LOG_EV_CMD:     return "指令下发";
        default:             return "未知事件";
    }
}

static const char *log_level_cn(const log_rec_t *rec)
{
    if (rec->ev == LOG_EV_ALARM) {
        if (rec->node == 2U) {
            if (rec->level >= 4U) return "冷却异常";
            if (rec->level == 3U) return "三级高温";
            return "异常";
        }
        if (rec->level >= 4U) return "二级紧急";
        if (rec->level == 3U) return "一级异常";
        return "异常";
    }
    if (rec->ev == LOG_EV_RECOVER) return "已恢复";
    return "—";
}

static const char *log_op_cn(const log_rec_t *rec)
{
    if (rec->ev == LOG_EV_CMD) {
        if (rec->op == 1U) return "参数";
        if (rec->op == 2U) return "控制";
    }
    return "—";
}

static const char *log_n2_temp_state_cn(uint8_t level)
{
    switch (level) {
        case 0U: return "正常";
        case 1U: return "一级高温";
        case 2U: return "二级高温";
        case 3U: return "三级高温";
        case 4U: return "温度异常";
        default: return "未知";
    }
}

static const char *log_param_name_cn(uint8_t node, uint8_t op, uint8_t idx)
{
    static const char * const n1_param[7] = {
        "温度上限", "温度下限", "湿度上限", "湿度下限",
        "光照目标值", "无人超时时间", "自动关灯延时"
    };
    static const char * const n1_ctrl[2] = {
        "模式", "灯光"
    };
    static const char * const n2_param[6] = {
        "温度一级阈值", "温度二级阈值", "温度三级阈值",
        "二级超时时间", "三级超时时间", "温度滞回阈值"
    };
    static const char * const n2_ctrl[3] = {
        "模式", "风扇", "百叶窗"
    };

    if (node == 1U && op == 1U && idx < 7U) return n1_param[idx];
    if (node == 1U && op == 2U && idx < 2U) return n1_ctrl[idx];
    if (node == 2U && op == 1U && idx < 6U) return n2_param[idx];
    if (node == 2U && op == 2U && idx < 3U) return n2_ctrl[idx];
    return "未知项目";
}

static const char *log_param_unit_cn(uint8_t node, uint8_t op, uint8_t idx)
{
    if (node == 1U && op == 1U) {
        if (idx <= 1U) return "℃";
        if (idx <= 3U) return "%";
        if (idx == 4U) return " Lux";
        if (idx <= 6U) return " min";
    } else if (node == 1U && op == 2U) {
        if (idx == 1U) return "%";
    } else if (node == 2U && op == 1U) {
        if (idx <= 2U || idx == 5U) return "℃";
        if (idx <= 4U) return " min";
    } else if (node == 2U && op == 2U) {
        if (idx == 1U || idx == 2U) return "%";
    }
    return "";
}

static const char *log_mode_cn(int16_t value)
{
    if (value == 0) return "自动";
    if (value == 1) return "手动";
    return "未知";
}

/* 把一条下发记录变成"温度上限由 35℃ 调整为 20℃"这种中文说明 */
static void log_build_cmd_detail_cn(const log_rec_t *rec, char *out, uint16_t size)
{
    const char *name;
    const char *unit;

    if (out == NULL || size == 0U) {
        return;
    }

    name = log_param_name_cn(rec->node, rec->op, rec->reason);
    unit = log_param_unit_cn(rec->node, rec->op, rec->reason);

    if ((rec->node == 1U && rec->op == 2U && rec->reason == 0U) ||
        (rec->node == 2U && rec->op == 2U && rec->reason == 0U)) {
        snprintf(out, size, "%s由 %s 调整为 %s", name,
                 log_mode_cn(rec->old_val), log_mode_cn(rec->value));
    } else {
        snprintf(out, size, "%s由 %d%s 调整为 %d%s", name,
                 (int)rec->old_val, unit, (int)rec->value, unit);
    }
}

/* 把节点1的位掩码展开成中文详细说明，例如"温度高于上限；湿度高于上限，故障码 0x05" */
static void log_build_n1_detail(uint8_t reason, char *out, uint16_t size)
{
    uint16_t used = 0U;

    if (out == NULL || size == 0U) {
        return;
    }
    out[0] = '\0';

    for (uint8_t i = 0U; i < LOG_N1_FAULT_NUM; i++) {
        if ((reason & s_n1_faults[i].mask) != 0U) {
            size_t remaining = (size_t)size - used;
            int n = snprintf(out + used, remaining, "%s%s",
                             (used > 0U) ? "；" : "", s_n1_faults[i].detail_name);
            if (n < 0) {
                break;
            }
            if ((size_t)n >= remaining) {
                out[size - 1U] = '\0';
                break;
            }
            used = (uint16_t)(used + (uint16_t)n);
        }
    }

    if (used == 0U) {
        snprintf(out, size, "未知故障");
        used = (uint16_t)strlen(out);
    }

    if ((size_t)used < (size_t)size) {
        snprintf(out + used, (size_t)size - used,
                 "，故障码 0x%02X", (unsigned)reason);
    }
}

/* =============================================================================
 * 环形缓冲
 * ========================================================================== */

void log_buff_init(log_buff_t *obj)
{
    if (obj == NULL) {
        return;
    }
    taskENTER_CRITICAL();
    obj->p_head = 0U;
    obj->count  = 0U;
    taskEXIT_CRITICAL();
}

void log_sd_init(void)
{
    if (s_log_sd_queue == NULL) {
        s_log_sd_queue = xQueueCreate(LOG_SD_QUEUE_LEN, sizeof(log_rec_t));
    }
}

bool log_buff_save(log_buff_t *obj, const log_rec_t *item)
{
    if (obj == NULL || item == NULL) {
        return false;
    }

    /* RAM 里的环形缓冲：满 30 条自动覆盖最旧的一条 */
    taskENTER_CRITICAL();
    obj->buf[obj->p_head] = *item;
    obj->p_head = (uint16_t)((obj->p_head + 1U) % LOG_NUM);
    if (obj->count < LOG_NUM) {
        obj->count++;
    }
    taskEXIT_CRITICAL();

    /* SD 任务拿一份副本。不要用带阻塞的发送，避免卡住 CAN/UI 任务。
     * 队列满时这份 SD 日志会丢，但 LCD 的环形缓冲仍然完整。 */
    if (s_log_sd_queue != NULL) {
        (void)xQueueSend(s_log_sd_queue, item, 0);
    }

    return true;
}

bool log_buff_get(const log_buff_t *obj, uint16_t idx, log_rec_t *out)
{
    uint16_t head;
    uint16_t count;

    if (obj == NULL || out == NULL) {
        return false;
    }

    taskENTER_CRITICAL();
    head  = obj->p_head;
    count = obj->count;
    if (idx >= count) {
        taskEXIT_CRITICAL();
        return false;
    }
    *out = obj->buf[(uint16_t)((head + LOG_NUM - 1U - idx) % LOG_NUM)];
    taskEXIT_CRITICAL();
    return true;
}

uint16_t log_buff_count(const log_buff_t *obj)
{
    uint16_t count;

    if (obj == NULL) {
        return 0U;
    }
    taskENTER_CRITICAL();
    count = obj->count;
    taskEXIT_CRITICAL();
    return count;
}

uint16_t log_buff_head(const log_buff_t *obj)
{
    uint16_t head;

    if (obj == NULL) {
        return 0U;
    }
    taskENTER_CRITICAL();
    head = obj->p_head;
    taskEXIT_CRITICAL();
    return head;
}

bool log_sd_read(log_rec_t *item, uint32_t timeout_ms)
{
    if (s_log_sd_queue == NULL || item == NULL) {
        return false;
    }
    return xQueueReceive(s_log_sd_queue, item, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

/* =============================================================================
 * 格式化：记录里只存数字和代码，显示/写文件时再变成文字
 * ========================================================================== */

void log_format_short(const log_rec_t *rec, char *out, uint16_t size)
{
    const char *node;

    if (rec == NULL || out == NULL || size == 0U) {
        return;
    }

    node = log_node_name(rec->node);

    switch (rec->ev) {
        case LOG_EV_ALARM:
            if (rec->node == 2U) {
                snprintf(out, size, "%02u:%02u %s %s",
                         rec->hour, rec->min, node, log_n2_alarm_text(rec->level));
            } else {
                snprintf(out, size, "%02u:%02u %s %s",
                         rec->hour, rec->min, node, log_n1_alarm_text(rec->reason));
            }
            break;

        case LOG_EV_RECOVER:
            snprintf(out, size, "%02u:%02u %s Recover", rec->hour, rec->min, node);
            break;

        case LOG_EV_ACK:
            snprintf(out, size, "%02u:%02u %s Ack", rec->hour, rec->min, node);
            break;

        case LOG_EV_CMD:
            snprintf(out, size, "%02u:%02u %s Cmd %s",
                     rec->hour, rec->min, node,
                     (rec->op == 2U) ? "Ctrl" : "Param");
            break;

        default:
            snprintf(out, size, "%02u:%02u %s", rec->hour, rec->min, node);
            break;
    }
}

void log_format_detail(const log_rec_t *rec, char lines[5][24])
{
    uint8_t i;
    uint8_t count;
    uint8_t shown;
    const char *node;

    if (lines == NULL) {
        return;
    }
    for (i = 0U; i < 5U; i++) {
        lines[i][0] = '\0';
    }
    if (rec == NULL) {
        return;
    }

    node = log_node_name(rec->node);

    /* 第 1 行：日期 + 时分（秒只写进 SD，不在 160x128 小屏上挤） */
    snprintf(lines[0], 24, "20%02u-%02u-%02u %02u:%02u",
             rec->year, rec->mon, rec->day, rec->hour, rec->min);

    switch (rec->ev) {
        case LOG_EV_ALARM:
            snprintf(lines[1], 24, "%s Alarm L%u", node, (unsigned)rec->level);

            if (rec->node == 2U) {
                snprintf(lines[2], 24, "Temp State %s", log_n2_temp_state(rec->reason));
                snprintf(lines[3], 24, "Reason %s", log_n2_alarm_text(rec->level));
            } else {
                count = log_n1_fault_count(rec->reason);
                shown = 0U;
                if (count == 0U) {
                    snprintf(lines[2], 24, "Reason Unknown");
                } else {
                    for (i = 0U; i < LOG_N1_FAULT_NUM && shown < 3U; i++) {
                        if ((rec->reason & s_n1_faults[i].mask) == 0U) {
                            continue;
                        }
                        if (count > 3U && shown == 2U) {
                            snprintf(lines[4], 24, "+%u More", (unsigned)(count - 2U));
                            break;
                        }
                        snprintf(lines[2U + shown], 24, "Reason %s", s_n1_faults[i].short_name);
                        shown++;
                    }
                }
            }
            break;

        case LOG_EV_RECOVER:
            snprintf(lines[1], 24, "%s Recover", node);
            if (rec->node == 2U) {
                snprintf(lines[2], 24, "Temp State %s", log_n2_temp_state(rec->reason));
                snprintf(lines[3], 24, "Alarm Cleared");
            } else {
                snprintf(lines[2], 24, "Alarm Cleared");
            }
            break;

        case LOG_EV_ACK:
            snprintf(lines[1], 24, "%s Ack", node);
            snprintf(lines[2], 24, "Manual Ack");
            break;

        case LOG_EV_CMD:
            snprintf(lines[1], 24, "%s Cmd %s", node,
                     (rec->op == 2U) ? "Ctrl" : "Param");
            snprintf(lines[2], 24, "Item %s",
                     log_param_name(rec->node, rec->op, rec->reason));
            snprintf(lines[3], 24, "Old %d", (int)rec->old_val);
            snprintf(lines[4], 24, "New %d", (int)rec->value);
            break;

        default:
            snprintf(lines[1], 24, "%s", node);
            break;
    }
}

/* SD 卡和 LCD 只共用 16 字节 log_rec_t；渲染文本由两边各自生成。
 * LCD 用 log_format_short/detail（ASCII，避免字库和屏幕宽度问题）；
 * SD 用本函数（中文详细说明，只写文件，不占 LCD 的字库/文本内存）。 */
void log_format_csv(const log_rec_t *rec, char *out, uint16_t size)
{
    char old_buf[24];
    char new_buf[24];

    if (rec == NULL || out == NULL || size == 0U) {
        return;
    }

    s_csv_detail[0] = '\0';

    if (rec->ev == LOG_EV_ALARM) {
        if (rec->node == 2U) {
            if (rec->reason >= 4U) {
                snprintf(s_csv_detail, sizeof(s_csv_detail),
                         "温度状态异常（L%u），冷却异常，故障码 0x%02X",
                         (unsigned)rec->reason, (unsigned)rec->reason);
            } else {
                snprintf(s_csv_detail, sizeof(s_csv_detail),
                         "温度状态为%s（L%u），故障码 0x%02X",
                         log_n2_temp_state_cn(rec->reason),
                         (unsigned)rec->reason, (unsigned)rec->reason);
            }
        } else {
            log_build_n1_detail(rec->reason, s_csv_detail, sizeof(s_csv_detail));
        }
    } else if (rec->ev == LOG_EV_RECOVER) {
        if (rec->node == 2U) {
            snprintf(s_csv_detail, sizeof(s_csv_detail),
                     "温度状态为%s（L%u），告警解除",
                     log_n2_temp_state_cn(rec->reason), (unsigned)rec->reason);
        } else {
            snprintf(s_csv_detail, sizeof(s_csv_detail), "异常解除，全部故障已清除");
        }
    } else if (rec->ev == LOG_EV_ACK) {
        snprintf(s_csv_detail, sizeof(s_csv_detail), "人工长按确认报警");
    } else if (rec->ev == LOG_EV_CMD) {
        log_build_cmd_detail_cn(rec, s_csv_detail, sizeof(s_csv_detail));
    }

    if (rec->ev == LOG_EV_CMD) {
        snprintf(old_buf, sizeof(old_buf), "%d", (int)rec->old_val);
        snprintf(new_buf, sizeof(new_buf), "%d", (int)rec->value);
    } else {
        snprintf(old_buf, sizeof(old_buf), "—");
        snprintf(new_buf, sizeof(new_buf), "—");
    }

    snprintf(out, size,
             "20%02u-%02u-%02u %02u:%02u:%02u,%s,%s,%s,0x%02X,%s,%s,%s,%s\r\n",
             rec->year, rec->mon, rec->day, rec->hour, rec->min, rec->sec,
             log_node_cn(rec->node), log_event_cn(rec->ev), log_level_cn(rec),
             (unsigned)rec->reason, log_op_cn(rec), old_buf, new_buf, s_csv_detail);
}
