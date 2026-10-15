#pragma once
#include "lcdxx_driver.h"
#include <stdint.h>


#define start_x (3)
#define end_x (156)

#define top_start_y (3)
#define top_end_y (20)

#define middle_start_y (22)
#define middle_end_y (105)

#define bottom_start_y (107)
#define bottom_end_y (124)


//每一个菜单项功能是什么
typedef enum{
    Item_SubMenu=0,     //进一步展开菜单 - 他不通过回调函数去调用业务函数刷新界面    本质是通过属性判断 是显示
    Item_Param_int,     //调整参数              //判断该菜单项是否是调整参数
    Item_Action         //调用函数              只在没有下级目录的菜单项进行绑定    //且不用来绘制ui 只用来干私活
}item_type_t;   
 
//定义每一个菜单项消息
//typedef struct menu_item_t 引用自身要提前声明不能放后面
typedef struct menu_item_t{

    const char *title;            // 菜单文本名称
    item_type_t type;             // 节点类别
    const struct menu_item_t *parent;   // 父节点（长按返回时跳转）   — 退回上级目录
    uint8_t parent_count;
    const struct menu_item_t *children; // 子节点数组指针 — 用于方便展开下一级目录
    uint8_t child_count;          // 子节点数量

    void (*action)(void);         // 动作回调函数

    /*      参数调节专用字断        */
    void *param_ptr;              // 绑定的数值指针（用于现场改参）

    //数值
    int16_t min_val;              // 最小值（如 0）
    int16_t max_val;              // 最大值（如 100）
    int16_t step;                 // 旋转一格的步进量（如 5 或 10）


}menu_item_t;                    

//用于整个层级架构遍历 来回走动 记录当前位置 
typedef struct {
    const menu_item_t * cur_menu; //当前目录组
    uint8_t       item_count;       //菜单项有几个
    uint8_t       win_top;          //对应当前顶行
  //  uint8_t       win_bottom;       //对应当前底部
    int8_t        cursor;           //游标值
    uint8_t       is_editing;     // 0: 菜单导航模式; 1: 旋钮调参模式

}UI_Manage_t;


#define middle_row_count 5

//全局维护这一个数组
extern char lcd_label[7][32];


void UI_Init(lcdxx_dev *dev);
void UI_Periodic_Update(lcdxx_dev *dev);
void UI_HandleEc11Event(lcdxx_dev *dev, uint8_t event);

//全局通过这个对象管理
extern UI_Manage_t UI_Content;


//边框刷新
void border_refresh(lcdxx_dev *dev);

//一级菜单
extern menu_item_t sys_main[];

//二级菜单
extern menu_item_t node_sub[];
extern menu_item_t log_sub[];

//三级菜单
extern menu_item_t node1_detail[];  //包含  底部—人工控制       中间-节点检测状态
extern menu_item_t node2_detail[];

extern menu_item_t node2_param[];   //  设置自动状态下的参数阈值
extern menu_item_t node1_param[];
//四级菜单
extern menu_item_t node1_control[];
extern menu_item_t node2_control[];

//node1参数             //温度 -上  下 | 湿度 上 - 下  | 光照   | 无人  |延时 
extern int16_t node1_param_con[7];  //0-6
//node1控制参数
extern int16_t node1_cont_p[2];//模式 模式为0/1 手动/自动  灯光 灯光为0-100%

//node2控制参数
extern int16_t node2_cont_p[3];//模式 模式为0/1 手动/自动 