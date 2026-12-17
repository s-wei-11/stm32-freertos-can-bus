#include "PID.h"
#include <math.h> // 使用 fabsf() 取绝对值

/**
 * @brief   PID对象初始化
 * 
 * @param obj   pid对象
 * @param kp    p比例系数
 * @param ki    i比例系数
 * @param kd    d比例系数
 * @param i_up_limit    积分上限        （建议out—max的30%~50%）    太小可能P消失时 无法保持“悬停”
 * @param i_down_limit  积分下限
 * @param i_seq         积分分离值-（误差多少以内启动I项）
 * @param out_max       输出最大值
 * @param out_min       输出最小值
 */
void PID_Init(pid_t * obj,float kp,float ki,float kd,float i_up_limit,float i_down_limit,float i_seq,float out_max,float out_min)
{
    obj->kp = kp;   obj->ki = ki;   obj->kd = kd;   
    obj->i_up_limit = i_up_limit;   obj->i_seq_thresh = i_seq;    obj->out_max = out_max;  obj->out_min = out_min;
    obj->i_down_limit = i_down_limit;   //下限
    //清空一下运行状态
    PID_Reset(obj);
}

/**
 * @brief 清空 PID 历史状态（在从手动模式切换到自动 PID 模式瞬间务必调用一次！）
 */
void PID_Reset(pid_t *pid)
{
    pid->target_value  = 0.0f;
    pid->current_value = 0.0f;
    pid->last_value    = 0.0f;
    pid->error         = 0.0f;
    pid->i_term        = 0.0f;
    pid->output        = 0.0f;
    pid->symbol_run  = 1;     // 标记下次计算为第一拍
}

void PID_Calculate(pid_t * obj,float target,float current)
{
    float P_out = 0;
    float I_out = 0;
    float D_out = 0;

    obj->target_value = target;
    obj->current_value = current;

    obj->error = obj->target_value - obj->current_value;    //误差

    //P-out计算
    P_out = obj->kp * obj->error;

    //I-out 计算
    /* 1. 积分分离判断：正负误差绝对值过大时，关闭积分并清零 (防止初始启动大误差饱和) */
    if (fabsf(obj->error) > obj->i_seq_thresh) 
    {
       // obj->i_term = 0.0f;   //理论清零-实际应用-不推荐清0
    }
    else 
    {
        /* 2. 累加计算：在分离阈值内，正常将本次增量累加入积分项 */
        obj->i_term += (obj->error * obj->ki);

        /* 3. 积分限幅 (Anti-Windup)：必须紧随累加之后，约束最终输出 */
        if (obj->i_term > obj->i_up_limit) 
        {
            obj->i_term = obj->i_up_limit;
        }
        else if (obj->i_term < obj->i_down_limit) 
        {
            obj->i_term = obj->i_down_limit;
        }
    }
    I_out = obj->i_term;

    //D-out计算
    D_out = (obj->last_value - obj->current_value) * obj->kd;   //使用微分先行
    if(obj->symbol_run == 1)//避免开机第一次微分暴冲
    {
        D_out = 0.0f;
        obj->symbol_run = 0;  
    }

    /* ★ 核心修复：更新历史测量值，供下一拍微分计算使用 */
    obj->last_value = obj->current_value;
    obj->last_error = obj->error;   //暂时用不上

    //计算实际输出
    obj->output = P_out + I_out + D_out;   
    if(obj->output >= obj->out_max) obj->output = obj->out_max;
    if(obj->output <= obj->out_min) obj->output = obj->out_min;
}