#ifndef __FONT_H__
#define __FONT_H__
#include <stdint.h>

//注意此字符库全部用的是utf-8取模   阴码 + 逐行式 + 顺向


typedef struct {
    char Index[4];     // 存储汉字字符串 (UTF-8通常占3个字节，加上结束符'\0'需要4个字节)
    uint8_t Msk[32];   // 存储 16x16 的图像数据 (占用32字节)
} ChineseFont_t;

// 【修改重点】：.h 文件中只能有声明 (extern)，绝对不能有定义
extern const uint8_t ascii_font[95][16];




// 【修改重点】：将 RAM 变量改为宏定义常量。
// 以后加了几个字，就把这里的数字改成几。不占用单片机 RAM，且查找速度最快。
// 107 个旧字 + 界面补充 19 个字 + SD 中文说明补充 28 个字。
#define CH_FONT_COUNT (154U)
extern const ChineseFont_t CH_Font[CH_FONT_COUNT];




// ==================== 16x16 单色小图标（定义在 font.c） ====================
// 说明：每个图标 32 字节 = 16x16 像素，配合 lcdxx_show_icon() 使用。
extern const uint8_t ICON_THERMOMETER[32];   // 温度计  —— 温度上/下限
extern const uint8_t ICON_BULB[32];          // 灯泡    —— 灯光
extern const uint8_t ICON_WATER_DROP[32];    // 水滴    —— 湿度上/下限
extern const uint8_t ICON_WARNING[32];       // 警告    —— 异常日志
extern const uint8_t ICON_SUN[32];           // 太阳    —— 光照
extern const uint8_t ICON_FAN[32];           // 风扇    —— 风扇
extern const uint8_t ICON_BLINDS[32];        // 百叶窗  —— 百叶窗开度
extern const uint8_t ICON_CHECK[32];         // 对号    —— 下发成功
extern const uint8_t ICON_CROSS[32];         // 错号    —— 下发失败
extern const uint8_t ICON_HOURGLASS[32];     // 沙漏    —— 超时时间(min)
extern const uint8_t ICON_CLOCK[32];         // 钟表    —— 延时(min)
extern const uint8_t ICON_BELL[32];          // 报警铃  —— CAN 异常(新增)
extern const uint8_t ICON_BOLT[32];          // 闪电    —— CAN 紧急(新增)


//图片外部接口
extern const uint8_t gImage_image[32256];
//extern const uint8_t image_data[113280];
#endif