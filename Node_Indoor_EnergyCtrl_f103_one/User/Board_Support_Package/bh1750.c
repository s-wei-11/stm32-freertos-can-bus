#include "bh1750.h"



void BH1750_init(BH1750_t *dev,GPIO_TypeDef *port_scl,uint16_t pin_scl,GPIO_TypeDef *port_sda,uint16_t pin_sda)
{
    dev->port_scl = port_scl;     dev->pin_scl = pin_scl;
    dev->port_sda = port_sda;     dev->pin_sda = pin_sda;
    dev->lux_value = 0; //初始为0
}

static bool bh1750_is_ready(void)
{
    if(HAL_I2C_IsDeviceReady(&hi2c2,Dev_ADDR(1),60,180)==HAL_OK)
    {
        return true;
    }
    return false;
}

// 底层读取函数，只负责拼装数据并换算
/**
 * @brief 读取数据
 * 
 * @param dev 传入对象
 * @return true 
 * @return false 
 */
static bool BH1750_ReadData(BH1750_t *dev)
{
    uint8_t rx_buffer[2] = {0};
    
    // 读操作，地址最低位要或上 1
    if (HAL_I2C_Master_Receive(&hi2c2, Dev_ADDR(1) | 0x01, rx_buffer, 2, 20) != HAL_OK) {
        return false; // 失败
    }
    
    // 高字节在前，低字节在后
    uint16_t raw_data = (rx_buffer[0] << 8) | rx_buffer[1];
    dev->lux_value = (uint16_t)(raw_data / 1.2f); // 换算成 Lux
    
    return true; // 成功
}

/**
 * @brief 单次读取-所读取值存在dev对象中
 * 
 * @param dev 
 * @return true 
 * @return false 
 */
bool BH1750_Read_Single(BH1750_t *dev)
{
    uint8_t cmd = MODE_H1_single;
    
    // 1. 发指令
    if (HAL_I2C_Master_Transmit(&hi2c2, Dev_ADDR(1), &cmd, 1, 20) != HAL_OK) return false;
    
    // 2. 等它测完 (H分辨率等180ms，L分辨率等24ms)
    if(bh1750_is_ready())
    {
        if(BH1750_ReadData(dev))return true;
        else{return false;}
    }

    return false; 
}


// 开启连续测量（初始化时调用一次即可）
bool BH1750_Start_Continuous(void)
{
    uint8_t cmd = MODE_H1_continue; // 0x10
    
    if (HAL_I2C_Master_Transmit(&hi2c2, Dev_ADDR(1), &cmd, 1, 20) != HAL_OK) return false;
    
    if(bh1750_is_ready())return true; // 第一次测量需要等待，之后就不用了
    return false;
}

// 随时调用这个函数读取最新的 Lux 值
bool BH1750_Read_Continuous(BH1750_t *dev)
{
    // 直接读，不用发指令，也不用加延时
    if(BH1750_ReadData(dev))return true;
    return false; 

}


void I2C2_Recovery(void)
{

    /* 先反初始化 HAL I2C2，将 hi2c2.State 状态机打回 HAL_I2C_STATE_RESET */
    HAL_I2C_DeInit(&hi2c2);
    for (volatile int d = 0; d < 200; d++);
    // /* 从 RCC 寄存器层面强制复位 I2C2 外设，彻底清除锁死的 BUSY/ARLO/BERR 标志 */
    // __HAL_RCC_I2C2_FORCE_RESET();
    // 
    // __HAL_RCC_I2C2_RELEASE_RESET();

    /* 重新调用 CubeMX 生成的初始化函数，恢复 GPIO_MODE_AF_OD 及 I2C2 外设配置 */
    MX_I2C2_Init();
}