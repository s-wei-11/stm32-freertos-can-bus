#pragma once

#include "i2c.h"
#include <stdint.h>
#include "stdbool.h"

/*
                返回的数据为16位 高位在前
    高分辨率 指令发送后最多等 180ms   | 低分辨率 最多等24ms
    ------------------------------------------------------
常见：[     lux光线强度对照      ]
    50~150       lux     要补光
    100~300      lux     正常普通室内/休息室
    300~500      lux     看书/工作 最适合光照
    500~1000     lux     阴天户外
    10000~25000  lux     晴天户外
    32000~130000 lux     正午直射
*/

//写地址-读需要或1      //high 0xb8 low 0x46
#define Dev_ADDR(x) ((x)?(0xb8):(0x46)) //  X 为1 地址线接高-器件地址：X为0 地址线接低-器件地址

#define Bhx_RESET (0X07)    //reset并清除寄存器数据
/*  连续测量-指令   */
//测量时间120ms
#define MODE_H1_continue   (0x10)    //H分辨率模式1
#define MODE_H2_continue   (0x11)    //H分辨率模式2
//测量时间16ms
#define MODE_L_continue    (0x13)    //L分辨率模式 

/*  单次测量-指令   */
//测量时间120ms
#define MODE_H1_single   (0x20)    //H分辨率模式1       - 推荐
#define MODE_H2_single   (0x21)    //H分辨率模式2
//测量时间16ms
#define MODE_L_single    (0x23)    //L分辨率模式 



typedef struct{
    GPIO_TypeDef * port_scl;
    uint16_t       pin_scl;
    GPIO_TypeDef * port_sda;
    uint16_t       pin_sda;

    volatile uint16_t       lux_value;
}BH1750_t;


/*  灵敏度调节 [这里暂时不用-只有需要有外壳进行动态补偿-或者极亮|极暗才需要] */
//需先发送地址 8bit 再发送
//注意 测量灵敏度调节为2倍-测量时间也需要两倍
//且16bit需要分两段发-先发：器件地址+高8位 再发：器件地址+高8位
                    //high-8bit    low-bit 
// #define MGT ((uint16_t))    //0100 0xxx - 011x xxxxx

//初始化
void BH1750_init(BH1750_t *dev,GPIO_TypeDef *port_scl,uint16_t pin_scl,GPIO_TypeDef *port_sda,uint16_t pin_sda);

bool BH1750_Read_Single(BH1750_t *dev);    //单次读

//连续读
bool BH1750_Start_Continuous(void);
bool BH1750_Read_Continuous(BH1750_t *dev);                    

void I2C2_Recovery(void);