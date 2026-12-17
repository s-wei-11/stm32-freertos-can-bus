#include "dht11.h"
#include "delay.h"
#include "stm32f1xx_hal.h"



#include <stdint.h>



/*
// 最开始手搓的 
uint8_t dh_data_val[5]={0};     //最终正确数据存放地
void dht11_init()
{
    dht11_pin_high;
    HAL_Delay(1000);//上电等待一秒

}

uint8_t dht11_receive(void)
{
    uint8_t dh_data_buf[5]={0};     //缓存中间值 每次刷新
    uint8_t check=0;
    uint8_t tim=0;//超时记录表
    dht11_pin_low;
    HAL_Delay(19);//起始信号
    dht11_pin_high;
    __disable_irq();
    //程序死在这里了 应该是只判断一次
    while (dht11_read){ delay_us(1); if (++tim > 100) goto error; }//等待下从设备响应 此时为0可进入下一步
    tim=0;
    while (!dht11_read){ delay_us(1); if (++tim > 100) goto error; }//等待拉高进入设备响应第二段
    tim=0;
    while(dht11_read){ delay_us(1); if (++tim > 100) goto error; }//等待设备响应信号结束
    for (uint8_t i=0; i<40; i++) 
    {
        tim=0;
        while(!dht11_read){ delay_us(1); if (++tim > 100) goto error; } // 等待数据变为1  度过数据不稳定的前54us  
        delay_us(30);//卡入0和1之间的检测地带 如果为0说明上一个数据为0  且当数据为0后续操作会影响时序
        //上一步的while（!dht11_read）刚好可以拉平后面操作对时序的影响（后面一个bit的接收处理肯定用不了54us）
       
        dh_data_buf[i/8]|=(dht11_read<<(7-(i%8)));//采集数据
        if (dht11_read) {
            //为1 
            tim=0;
            while(dht11_read){ delay_us(1); if (++tim > 100) goto error; }  //必须等待一数据信号完整过去；为0不用管
        }
    }
    //40bit数据发完后 要持续拉低电54us  将从设备引脚才可变为接收指令状态
    tim=0;
    while(!dht11_read){ delay_us(1); if (++tim > 100) goto error; }
    __enable_irq();
     //处理数据校准 切记结果产生进位 | 与 + 完全不同
    check=dh_data_buf[0]+dh_data_buf[1]+dh_data_buf[2]+dh_data_buf[3];
    if(check==dh_data_buf[4])
    {
        for(uint8_t i=0;i<5;i++)
        {
            dh_data_val[i]=dh_data_buf[i];
        }
        return 1;
    }
    else {
        return 0;
    }
error :
    __enable_irq();
    return 0; // 失败
}



// 1. 函数返回值必须改为有符号数 int16_t
int16_t dht11_getvalue(data_type x)
{
    int16_t value = 0;
    
    if (dht11_receive()) // 数据读取成功
    {
        if (x == dht11_hum) // 湿度（湿度永远为正数）
        {
            value = (int16_t)dh_data_val[0] * 10 + dh_data_val[1];
        }
        else // 温度
        {
            // 2. 检查 dh_data_val[3] 最高位（Bit 7）是否为 1
            if (dh_data_val[3] & 0x80) 
            {
                // 负温度：用 & 0x7F 剥离最高位的符号标志位
                uint8_t temp_dec = dh_data_val[3] & 0x7F; 
                
                // 计算出绝对值后加上负号
                value = -((int16_t)dh_data_val[2] * 10 + temp_dec); 
            }
            else 
            {
                // 正温度：正常计算
                value = (int16_t)dh_data_val[2] * 10 + dh_data_val[3]; 
            }
        }
    }
    else 
    {
        return -9999; // 3. 错误码也需要设计成特殊值，不能简单返回 0（因为 0 也是合法温度）
    }
    
    return value; // 放大 10 倍输出，如 -10.5℃ 返回 -105
}
*/






////////////////////////////////



/**
 * @brief dht11硬件资源绑定 给结构体变量赋值
 *        也就是为每一个dht11指定通通
 * @param dev   dht11的结构体变量
 * @param portx dht11那个端口
 * @param pinx  dht11哪个引脚
 * @note  参数之外的成员也赋值了 防止野值
 */
void DHT11_Init(DHT11_t *dev, GPIO_TypeDef *portx, uint16_t pinx)
{
    dev->portx=portx;
    dev->pinx=pinx;
    dev->humidity=0;
    dev->temperature=0;
    dev->is_valid=0;
    
    HAL_GPIO_WritePin(dev->portx, dev->pinx, GPIO_PIN_SET);
    HAL_Delay(1000);//初始上电 暂停1s
}

uint8_t dht_getvalue(DHT11_t * dh)
{
    uint8_t dh_data_buf[5]={0};     //缓存中间值 每次刷新
    uint16_t check=0;
    uint8_t tim=0;
    //初始化时拉高过
    dht_pin_low(dh);
    HAL_Delay(19);
    dht_pin_high(dh);
    while(dht_read(dh)){delay_us(1);if(tim++>80)goto error;}//等待释放结束 直到进入从机第一个低电平应答信号
    tim=0;

    __disable_irq();
    while(!dht_read(dh)){delay_us(1);if(tim++>80)goto error;}//等待低电平应答信号结束
    tim=0;
    while(dht_read(dh)){delay_us(1);if(tim++>80)goto error;}   //等待高电平结束
    tim=0;
    for (uint8_t i=0; i<40; i++) {
        while(!dht_read(dh)){delay_us(1);if(tim++>80)goto error;}   //等待低电平过去 并校准时序
        tim=0;
        delay_us(30);
        dh_data_buf[i/8] |=(dht_read(dh)<<(7-(i%8)));
        if (dht_read(dh)) //若为1                                                                                                                                                                                                                                                                      
        {
            while(dht_read(dh)){delay_us(1);if(tim++>80)goto error;}   //等待高电平结束
            tim=0;
        }
    }
    while(!dht_read(dh)){delay_us(1);if(tim++>80)goto error;}   //等待最后一个长低电平——结束信号过去
    
    __enable_irq();
    check=dh_data_buf[0]+dh_data_buf[1]+dh_data_buf[2]+dh_data_buf[3];
    if (check==dh_data_buf[4])
    {
        //数值正确 
        dh->is_valid=1;
        dh->humidity=dh_data_buf[0]*100+dh_data_buf[1];//数值放大100倍
        if(!!(dh_data_buf[3]&0x80))
        {
            //此时温度为负数
            dh->temperature=-(dh_data_buf[2]*100+(dh_data_buf[3]&(~0x80)));
        }
        else {
            dh->temperature=(dh_data_buf[2]*100+dh_data_buf[3]);
        }
        return 1;
    }
    else {
        dh->is_valid=0;
        return 0;
    }


error:
    __enable_irq();
    dh->is_valid=0;//读取失败
    return 0;
}

