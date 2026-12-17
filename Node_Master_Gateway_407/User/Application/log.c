#include "log.h"
#include "lcdxx_driver.h"

log_ev_t log_event =  LOG_NORMAL; //全局log-event事件 //初始化 normal

log_buff_t log_buff_one;    //buff对象



void log_buff_init(log_buff_t *obj)
{
    obj->p_head = 0;
    obj->t_tail = 0;
} 

/**
 * @brief 将异常发生时的数据写入buff
 * 
 * @param obj 
 * @param item 
 * @note 注意 30条实际数据只有30-1
 * @return true     写入成功
 * @return false    写入失败 没有空间可以写了
 */
bool log_buff_save(log_buff_t *obj, const log_rec_t *item)
{
    uint16_t next = (obj->p_head + 1) % LOG_NUM;    //先判空 下次写入会不会覆盖数据
    //如果下次写追上tail则返回 - 牺牲一个格子 避免数据产生丢失或覆盖
    if(next == obj->t_tail )return false;   //这个时候 说明 没有空间可供下次写入了
    obj->buf[obj->p_head] = *item;
    obj->p_head = next;
    return true;
}

/**
 * @brief 取出数据
 * 
 * @param obj 
 * @param item 
 * @return true     取出成功
 * @return false    取出失败
 */
bool log_buff_pop(log_buff_t *obj, log_rec_t *item)
{
    if(obj->p_head == obj->t_tail )return false; //没有空间可以取出
    *item = obj->buf[obj->t_tail];  //取出数据
    obj->t_tail = (obj->t_tail + 1) % LOG_NUM;
    return true;
}

