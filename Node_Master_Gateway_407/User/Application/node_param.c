#include "node_param.h"


#include "ds1302.h"
#include "i2c.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* =============================================================================
 * node_param.c — 参数掉电保存（AT24C02：256 字节 / 8 字节一页 / 写周期约 5ms）
 * -----------------------------------------------------------------------------
 * 什么时候可以调 param_save()：
 *   只能在任务里调用（一次约 40~50ms），不要在中断里调。
 *   [  使用消息通知 在task中调用   ]
 * ========================================================================== */

/* --- 存储位置 ------------------------------------------------------------ */
#define param_slot_addr   (0x0000U)  


/* --- 器件参数（AT24C02） -------------------------------------------------- */
#define PARAM_EEPROM_ADDR   (0xA0U)     /* 7 位地址 0x50 左移一位，HAL 要 8 位形式 */
#define PARAM_EEPROM_PAGE   (8U)        /* 页宽，跨页由 eeprom_write 自己拆 */
#define PARAM_EEPROM_SIZE   (256U)      /* AT24C02 总容量 */

/* =============================================================================
 * 编译期检查
 * ========================================================================== */
_Static_assert((sizeof(SysParam_t) % 2U) == 0U,
               "SysParam_t 必须是偶数字节，才能按半字处理");


/* =============================================================================
 * 默认值：第一次上电
 * ========================================================================== */
static const SysParam_t k_default_param = {
    .magic = param_magic,
    .node1_cont_p = { 0, 0 },                 /* 模式=自动, 灯光=0 */
    .node2_cont_p = { 0, 0, 0 },              /* 模式=自动, 风扇=0, 百叶窗=0 */
    .node1_param  = { 45, -10, 90, 10, 400, 5, 5 },
    .node2_param  = { 40, 60, 80, 10, 5, 2 },   /* ★ 修改 2026-10：补第 6 位 = 温度滞回阈值 2℃；前 5 位是原有默认值 */
};

/* RAM 里的工作副本：UI 改这个，保存时整条写 EEPROM */
SysParam_t g_param = {
    .magic = param_magic,
    .node1_cont_p = { 0, 0 },
    .node2_cont_p = { 0, 0, 0 },
    .node1_param  = { 45, -10, 90, 10, 400, 5, 5 },
    .node2_param  = { 40, 60, 80, 10, 5, 2 },   /* ★ 修改 2026-10：补第 6 位 = 温度滞回阈值 2℃；前 5 位是原有默认值 */
};

SysParam_t s_last_param; // 只用来做日志对比的 RAM 快照

//定义一个节点二数据对象 用于接收can数据帧  //这个不需要存储到eeprom 实时变化的 用于中控“菜单”实时显示
node2_total_state node2_state;
node1_total_state node1_state;

/**
 * @brief 读取参数-将数据读取至传入的obj对象
 * 
 * @param obj       
 * @return true   
 * @return false 
 */
bool param_read(SysParam_t * obj)
{
    uint8_t rx_data[sizeof(SysParam_t)];
    
    if(eeprom_read(&eeprom_one, param_slot_addr, rx_data , sizeof(rx_data)))
    {
        memcpy(obj, rx_data, sizeof(rx_data)); //将数据整体复制
        return true;
    }
    return false;
}

/**
 * @brief 将传入的obj对象数据 保存至eeprom 的 param_slot_addr（位置）
 * 
 * @param obj 
 * @return true 
 * @return false 
 */
bool param_save(const SysParam_t * obj)
{
    
    uint8_t *p_data=(uint8_t*)obj;
    if(eeprom_write(&eeprom_one,param_slot_addr ,(const uint8_t*)p_data ,sizeof(SysParam_t)))
    {
        return true;
    }//写入
    return false;
}



eeprom_t eeprom_one;                    /* EEPROM 设备对象 */
 /**
  * @brief 初始化eeprom设备 并进行一次数据读写
  * 
  * @param obj 
  */
bool param_init(SysParam_t * obj)
{
    (void)eeprom_init(&eeprom_one, &hi2c2, PARAM_EEPROM_ADDR, PARAM_EEPROM_PAGE, PARAM_EEPROM_SIZE);    //初始化对象

    //用于判断之前是否存储过数据
    uint8_t rx_data[sizeof(SysParam_t)];   
    eeprom_read(&eeprom_one, param_slot_addr, rx_data, sizeof(rx_data));
    SysParam_t * data = (SysParam_t*)rx_data;   

    if(data->magic!=param_magic)    //说明第一次上电
    {
        if(!param_save(&k_default_param))return false;   //存入备用默认值
    }
    if(!param_read(obj))return false;;    //再读取一次 将数据读取至 obj对象
    return true;
}

