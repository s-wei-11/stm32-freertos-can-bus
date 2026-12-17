#pragma once

/*
    e = target - current_value
    PWM = kp * e + ki * (i+=e) + kd * (e[i] - e [i-1])  //需要做微分先行
    //初始化
    last_value =0;
    current_value ;
    PWM = kp * e + ki * (i+=e) - kd * (current - last_value) 
    或
    PWM = kp * e + ki * (i+=e) + kd * ( last_value - current)   //D项必须为负数 用来做手动“刹车”
*/

#include <stdint.h>
#include <stdbool.h>
//使用微分先行

typedef struct{

    //参数比例项-后续调参
    float kp;
    float ki;
    float kd;

    // 限制保护项
    float i_up_limit;  //积分上限制              
    float i_down_limit;  //积分下限制             
    float i_seq_thresh; //积分分离阈值
    float out_max;  //PWM 最大值
    float out_min; //最小值

    // 运行时计算参数
    float   target_value;      //目标数值
    float   current_value;  //当前数值
    float   last_value  ;   //上次数值   - [ 用于微分先行 ]
    float   error;  //误差
    float   last_error; //上次误差  -   [ 不用微分先行就用这个计算D-out ]
    float   i_term;      //误差和    -   后面需要注意积分限幅   [也是 I_out 输出项]

    float   output;    //最终计算输出值-pwm

    uint8_t symbol_run; //用于开机时-判断是否第一次运行；“消灭第一次开机时的 【微分爆冲】 ”
}pid_t;

/*
    不同对象-pid 参数不同；上下限不同/积分限制等也不同 - 建立对象时手动给 
*/
void PID_Init(pid_t * obj,float kp,float ki,float kd,float i_up_limit,float i_down_limit,float i_seq,float out_max,float out_min);
void PID_Reset(pid_t *pid);
/*  不同pid 目标值也不一样 - 解耦  */
void PID_Calculate(pid_t * obj,float target,float current); //使用了微分先行-不需要需要改动内部驱动