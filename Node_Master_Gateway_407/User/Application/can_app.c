#include "can_app.h"
#include "can_middle.h"
#include "function.h"
#include "freertos.h"
#include "task.h"
#include "cmsis_os2.h"
#include "portmacro.h"
#include "projdefs.h"
#include "stdio.h"
#include "node_param.h"   // ★ 新增：下发直接取 g_param（和界面同一块内存，且掉电保存）
#include "menu.h"
#include "string.h"

#include "log.h"
#include <stdbool.h>
#include <stdint.h>
/* =====================================================================
   ★ 面向 UI 的控制指令出口（框架骨架）
   笔记：
     - 这里只是“组帧 + 调 Can_TxStdData”的最小骨架，报文 ID 和字节打包
       方式等你定了协议再改，菜单那边一行都不用动。
     - 节点 ACK 回来后，请在接收处理里调用
          UI_Commit_Send_State(SEND_ST_OK);   // 或 SEND_ST_FAIL
       让底部横幅从“下发中”切到“成功/失败”。
   ===================================================================== */
/* ★ 重要修正（笔记）：
   原来这里 extern 的是 menu_core.c 里的 node1_param_con / node1_cont_p / node2_cont_p
   这几个“影子数组”；而菜单项的 param_ptr 指向的是 g_param.xxx。
   结果就是：界面改了参数、底部进度条也动了，但真正发上总线的还是影子数组里的 0。
   “切手动 → 下发”这条链路会直接废掉：节点收到的模式永远是 0(自动)，界面永远解锁不了。
   现在统一改成读 g_param，保证“界面显示什么就下发什么”。
   影子数组仍然保留定义（menu.h 里有 extern 声明），但已经没人读它了。
   ---- 原来的写法（保留备查）----
   extern int16_t node1_param_con[7];   // 定义在 menu_core.c
   extern int16_t node1_cont_p[2];
   extern int16_t node2_cont_p[3];
*/

Can_data Can_data_queue[32];    //定义一个软件环形队列 

bool CanCmd_SendNode1Params(void)
{
    uint8_t buf[8] = {0};
     // 第 0~3 个参数直接截断低 8 位发送
    buf[0] = (uint8_t)g_param.node1_param[0]; // tem_max
    buf[1] = (uint8_t)g_param.node1_param[1]; // tem_min        //负数存入会自动截断做成补码
    buf[2] = (uint8_t)g_param.node1_param[2]; // hem_max
    buf[3] = (uint8_t)g_param.node1_param[3]; // hem_min

    // 第 4 个参数 (target_lux) 拆成高低位
    buf[4] = (uint8_t)((g_param.node1_param[4] >> 8) & 0xFF); // 高 8 位
    buf[5] = (uint8_t)(g_param.node1_param[4] & 0xFF);        // 低 8 位

    // 第 5、第 6 个参数顺延到 buf[6] 和 buf[7]
    buf[6] = (uint8_t)g_param.node1_param[5]; // time_out_min
    buf[7] = (uint8_t)g_param.node1_param[6]; // reserved
    
    bool state  =   Can_TxStdData(&hcan1, 0x111, buf, 8);    //发送8个字节 光照为两字节数据
    if(state ==true )
    {
        for(uint8_t i=0; i<7 ;i++)
        {
            if( g_param.node1_param[i] != s_last_param.node1_param[i] )
            {
                log_rec_t temporary_log = {0}; // 清零，防止未赋值字段带脏数据
                temporary_log.year   = ds1302_one.time_data.year;
                temporary_log.mon    = ds1302_one.time_data.mon;
                temporary_log.day    = ds1302_one.time_data.day;
                temporary_log.hour   = ds1302_one.time_data.hour;
                temporary_log.min    = ds1302_one.time_data.min;
                temporary_log.sec    = ds1302_one.time_data.sec;

                temporary_log.node    = 1;                               // 目标节点1（主机下发给节点1）
                temporary_log.ev      = LOG_EV_CMD;
                temporary_log.op      = 1;                               // 参数
                temporary_log.reason  = i;                               // 参数下标 (0~6)
                temporary_log.old_val = s_last_param.node1_param[i];     // 修改之前的数值
                temporary_log.value   = g_param.node1_param[i];          // 修改后的值 

                log_buff_save(&log_buff_one, &temporary_log);
                s_last_param.node1_param[i] = g_param.node1_param[i];    // 更新
            }
        }
    }

    return state;
}

bool CanCmd_SendNode1Control(void)
{
    uint8_t buf[8] = {0};
    buf[0] = (uint8_t)g_param.node1_cont_p[0];   // 模式 0自动/1手动
    buf[1] = (uint8_t)g_param.node1_cont_p[1];   // 灯光 0-100
    bool state = Can_TxStdData(&hcan1, 0x110, buf, 2);
    if(state == true)
    {
        for(uint8_t i = 0; i<2;i++) //参数只有两个
        {
            if(g_param.node1_cont_p[i] != s_last_param.node1_cont_p[i])
            {
                log_rec_t temporary_log = {0}; // 清零，防止未赋值字段带脏数据
                temporary_log.year   = ds1302_one.time_data.year;
                temporary_log.mon    = ds1302_one.time_data.mon;
                temporary_log.day    = ds1302_one.time_data.day;
                temporary_log.hour   = ds1302_one.time_data.hour;
                temporary_log.min    = ds1302_one.time_data.min;
                temporary_log.sec    = ds1302_one.time_data.sec;

                temporary_log.node    = 1;                               // 目标节点1（主机下发给节点1）
                temporary_log.ev      = LOG_EV_CMD;
                temporary_log.op      = 2;                               // 控制
                temporary_log.reason  = i;                               // 控制项下标 (0=模式 1=灯光)
                temporary_log.old_val = s_last_param.node1_cont_p[i];    // 修改之前的数值
                temporary_log.value   = g_param.node1_cont_p[i];         // 修改后的值 

                //  temporary_log.reason = node2_state.temp_level;
                //    temporary_log.level  = cur_n2_alarm; // 直接用过滤后的 0 / 3 / 4，不再误用 node1_state

                log_buff_save(&log_buff_one, &temporary_log);
                s_last_param.node1_cont_p[i] = g_param.node1_cont_p[i] ; // 发送成功且存完了 就将数值替换
            } 
        }
    }
    return state;        
}

bool CanCmd_SendNode2Control(void)
{
    uint8_t buf[8] = {0};
    buf[0] = (uint8_t)g_param.node2_cont_p[0];   // 模式
    buf[1] = (uint8_t)g_param.node2_cont_p[1];   // 风扇
    buf[2] = (uint8_t)g_param.node2_cont_p[2];   // 百叶窗
    bool state = Can_TxStdData(&hcan1, 0x120, buf, 3);
    if( state == true )
    {
        for (uint8_t i=0; i<3; i++) 
        {
            if(g_param.node2_cont_p[i] != s_last_param.node2_cont_p[i] )
            {
                log_rec_t temporary_log = {0}; // 清零，防止未赋值字段带脏数据
                temporary_log.year   = ds1302_one.time_data.year;
                temporary_log.mon    = ds1302_one.time_data.mon;
                temporary_log.day    = ds1302_one.time_data.day;
                temporary_log.hour   = ds1302_one.time_data.hour;
                temporary_log.min    = ds1302_one.time_data.min;
                temporary_log.sec    = ds1302_one.time_data.sec;

                temporary_log.node    = 2;                               // 目标节点2（主机下发给节点2）
                temporary_log.ev      = LOG_EV_CMD;
                temporary_log.op      = 2;                               // 控制
                temporary_log.reason  = i;                               // 控制项下标 (0=模式 1=风扇 2=百叶窗)
                temporary_log.old_val = s_last_param.node2_cont_p[i];    // 修改之前的数值
                temporary_log.value   = g_param.node2_cont_p[i];         // 修改后的值 

                log_buff_save(&log_buff_one, &temporary_log);
                s_last_param.node2_cont_p[i] = g_param.node2_cont_p[i] ; // 发送成功且存完了 就将数值替换
            }
        }
    }
    return state;
}

/* 参数帧的"有效标记"，必须与从节点 User\Application\function.h 里的
 * NODE2_MAGIC_NUM 完全一致；两边任何一边改了，从节点都会判成没写过、恢复默认值。
 * ★ 修改 2026-10：这一行原来夹在函数体上面，现在提到函数外单独成块并补上说明。
 *   值本身没变（还是 0x55AA），变的是发送时的字节序，见下面 CanCmd_SendNode2Params()。 */
#define NODE2_MAGIC_NUM  (0x55AA)

/* =====================================================================
 * 节点2 参数帧（0x121）
 * ---------------------------------------------------------------------
 * 从节点收到这一帧之后是直接
 *      memcpy(&threshold_one, Data, DLC);                       // node2 的 app_display.c
 *      eeprom_write(&eeprom_one, 0, &threshold_one, sizeof(threshold_one));
 * 也就是说：帧的字节布局必须和从节点的 node2_threshold（packed）结构体
 * 逐字节对齐，一个字节都不能错位：
 *
 *      [0][1]  magic_num          uint16_t，小端（低字节在前）
 *      [2]     temp_lev1_thresh   一级温度阈值
 *      [3]     temp_lev2_thresh   二级温度阈值
 *      [4]     temp_lev3_thresh   三级温度阈值
 *      [5]     timeout_lev2_min   二级驻留时间
 *      [6]     timeout_lev3_min   三级驻留时间
 *      [7]     hys_val            温度滞回阈值（uint8_t）
 *
 * ★ 这次改掉的两个问题：
 *   1) magic 原来发成了大端（先 0x55 后 0xAA）。从节点把前两个字节按 uint16_t
 *      读出来是 0xAA55，和它自己的 NODE2_MAGIC_NUM(0x55AA) 对不上，于是下次
 *      上电会被判定成"EEPROM 没写过"，参数全部恢复出厂值。
 *      → 必须按小端发：先低字节 0xAA，再高字节 0x55。
 *   2) 原来只发 5 字节，而且参数从 buf[2] 开始取的是 node2_param[2..4]，
 *      等于把"三级阈值"塞进了"一级阈值"的位置，后两个字段根本没发。
 *      → 现在 6 个参数一次发全，帧长 8 字节，正好是 CAN 单帧上限，不用分包。
 * ===================================================================== */

/* 参数在 RAM 里是 int16_t（菜单编辑器统一按半字读写），发上总线前夹到 uint8_t 范围，
 * 避免负数或超 255 的值被截断成不可预期的字节。 */
static uint8_t Param_ToU8(int16_t v)
{
    if (v < 0)   { return 0U; }
    if (v > 255) { return 255U; }
    return (uint8_t)v;
}

/* 帧里固定打包 6 个参数。以后要是给 node2_param 又加了一项，
 * 这里直接编译报错，提醒你同步改帧布局和从节点的 node2_threshold。 */
_Static_assert((sizeof(g_param.node2_param) / sizeof(g_param.node2_param[0])) == 6U,
               "0x121 帧 = 2 字节 magic + 6 个参数，改 node2_param 长度必须同步改帧");

bool CanCmd_SendNode2Params(void)
{
    uint8_t buf[8];
    uint8_t i;

    /* ★ 修改 2026-10：[0][1] magic 改成小端，先低字节再高字节。
-   原来发的是 buf[0]=高字节，从节点按 uint16_t 读出来成了 0xAA55，
-   于是下次上电判定"EEPROM 没写过"，参数被恢复默认值。 */
    buf[0] = (uint8_t)(NODE2_MAGIC_NUM & 0xFFU);
    buf[1] = (uint8_t)(NODE2_MAGIC_NUM >> 8);

    /* ★ 修改 2026-10：[2..7] 一次发全 6 个参数（一/二/三级阈值、二级/三级超时、温度滞回）。
-   原来是 for (i=2; i<5; i++) 取 node2_param[2..4]，结果三级阈值被当成一级阈值发出去，
-   超时和滞回两个字段根本没发；而且只发 5 字节，结构体后 3 个字节还是 EEPROM 里的旧值。 */
    for (i = 0U; i < 6U; i++) {
        buf[2U + i] = Param_ToU8(g_param.node2_param[i]);
    }

    /* ★ 修改 2026-10：帧长 5 → 8。8 字节 = magic(2) + 6 个参数，正好是 CAN 单帧上限 */ 

    bool state = Can_TxStdData(&hcan1, 0x121, buf, 8);

    if (state == true)
    {
        for (uint8_t i = 0U; i < 6U; i++) // 注意：是 6 个参数，不是 8 个字节（buf[0..1]是magic，不用比）
        {
            if (g_param.node2_param[i] != s_last_param.node2_param[i])
            {
                log_rec_t temporary_log = {0}; // 清零，防止未赋值字段带脏数据
                temporary_log.year   = ds1302_one.time_data.year;
                temporary_log.mon    = ds1302_one.time_data.mon;
                temporary_log.day    = ds1302_one.time_data.day;
                temporary_log.hour   = ds1302_one.time_data.hour;
                temporary_log.min    = ds1302_one.time_data.min;
                temporary_log.sec    = ds1302_one.time_data.sec;

                temporary_log.node    = 2;                               // 目标节点2（或按你图二写 0 表示主机下发）
                temporary_log.ev      = LOG_EV_CMD;                      // 事件：下发指令
                temporary_log.op      = 1;                               // 1=参数
                temporary_log.reason  = i;                               // 参数下标 (0~5)
                temporary_log.old_val = s_last_param.node2_param[i];     // 修改之前的数值
                temporary_log.value   = g_param.node2_param[i];          // 修改后的值

                log_buff_save(&log_buff_one, &temporary_log);
                s_last_param.node2_param[i] = g_param.node2_param[i];    // 更新快照
            }
        }
    }

    return state;
}
extern osMessageQueueId_t Can_queueHandle;  //can消息队列

extern osThreadId_t Can_taskHandle;     //can数据处理task
extern osThreadId_t Process_TaskHandle; //业务逻辑处理句柄-（主要菜单逻辑）
extern osThreadId_t Data_TaskHandle;    // 处理日志等数据

Can_data CanData_Queue[2];  //0 邮箱0   1邮箱1

void HAL_CAN_RxFifo0MsgPendingCallback(CAN_HandleTypeDef *hcan)             //can接收邮箱0      //接收异常/恢复 失败 成功等
{
     BaseType_t taskWoken =pdFALSE;
    if(hcan->Instance == CAN1)
    {
        if(HAL_CAN_GetRxMessage(hcan,CAN_RX_FIFO0,&CanData_Queue[0].C_id_t,CanData_Queue[0].Data)==HAL_OK)//接收成功
        {
            xQueueSendFromISR(Can_queueHandle, &CanData_Queue[0], &taskWoken);
        }
    }
     portYIELD_FROM_ISR(taskWoken);
}

CAN_RxHeaderTypeDef fifo1_phead_r;  //接收当前数据帧除 数据外的信息
uint8_t fifo_one_rxdata[8]={0};
void HAL_CAN_RxFifo1MsgPendingCallback(CAN_HandleTypeDef *hcan)             //can接收邮箱1      //接收常规信息
{
    BaseType_t taskWoken =pdFALSE;

    if(hcan->Instance == CAN1)
    {
        if(HAL_CAN_GetRxMessage(hcan,CAN_RX_FIFO1,&CanData_Queue[1].C_id_t,CanData_Queue[1].Data)==HAL_OK)//接收成功
        {
            xQueueSendFromISR(Can_queueHandle, &CanData_Queue[1], &taskWoken);
        } 
    }   
    portYIELD_FROM_ISR(taskWoken);
}
