#include "lcdxx_driver.h"
#include "menu.h"
#include "ds1302.h"
#include <stdint.h>
#include <stdio.h>
#include "ecode.h"


/*
四、 自己动手写时的极简四步落地法
建议你按照这个顺序来写，思路会极其顺畅，不会卡壳：

第 1 步：写死 3 个清屏与区域定义

宏定义三个区域的 Y 坐标范围（Top: 0~21, Body: 22~105, Footer: 106~127）；

封装三个基础函数：Clear_Top()、Clear_Body()、Clear_Footer()。

第 2 步：定义“页面结构体”

里面定义：父页面指针、draw_body 函数指针、draw_footer 函数指针、on_event 函数指针。

第 3 步：先写一个最简单的“页面 A”测试

给页面 A 写一个 draw_body_A()（只在中间打印几行文字）；

给页面 A 写一个 draw_footer_A()（在底部打印提示）；

在 on_event_A() 里面，收到旋转只改一个计数器并重新局部绘制中间。

第 4 步：接入页面跳转

写一个 Switch_To_Page(new_page) 函数：先把 Body 和 Footer 区域清空，更新全局当前页面指针为 new_page，然后调用新页面的 draw_body 和 draw_footer。

*/



//一级目录  每个元素都可看成一个父节点
menu_item_t sys_main[] = {
    {
        .title = "系统状态",
        .type  = Item_Action,       // 单击没有下级，停留在主看板
        .children = NULL,
        .child_count = 0,
        .action = NULL              // 不需要填 middle_update，由按键统一触发！
    },
    {
        .title = "节点",
        .type  = Item_SubMenu,      // 展开下级菜单
        .children = node_sub,       // 指向下方的二级子菜单数组！
        .child_count = 4,           // 子项有 4 个
        .action = NULL
    },
    {
        .title = "日志",
        .type  = Item_SubMenu,
        .children = log_sub,
        .child_count = 1,
        .action = NULL
    }
};






//下面有目录时 就需要用Item_Submenu
//节点下的二级菜单
menu_item_t node_sub[] ={
{
        .title = "Node1详情",        //
        .type  = Item_SubMenu,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .parent = sys_main,         //当前为二级菜单 指向一级菜单
        .children = node1_detail,
        .child_count = 5
    },
    {
        .title = "Node2详情",
        .type  = Item_Action,
        .action = NULL,
        .children = NULL,
        .child_count = 0
    },
    {
        .title = "Node1参数",        //
        .type  = Item_Action,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .children = NULL,
        .child_count = 0
    },
    {
        .title = "Node2参数",
        .type  = Item_Action,
        .action = NULL,
        .children = NULL,
        .child_count = 0
    }
};

//node1 节点详情 三级菜单
menu_item_t node1_detail[]=
{
    {
        .title = "温度上下限",        //
        .type  = Item_Action,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .children = NULL,
        .child_count = 0
    },
    {
        .title = "湿度上下限",        //
        .type  = Item_Action,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .children = NULL,
        .child_count = 0
    },
    {
        .title = "光照目标值",        //
        .type  = Item_Action,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .children = NULL,
        .child_count = 0
    },
    {
        .title = "无人超时-时间",        //
        .type  = Item_Action,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .children = NULL,
        .child_count = 0
    },
    {
        .title = "自动关灯延时",        //
        .type  = Item_Action,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .children = NULL,
        .child_count = 0
    }
};



//日志二级菜单
menu_item_t log_sub[]=
{
    {
        .title = "Abnormal_Log",
        .type  = Item_Action,
        .action = NULL,
        .children = NULL,
        .child_count = 0
    }
};
/*  全局UI链接管理  */
UI_Manage_t UI_Content ={
    .cur_menu = sys_main,
    .item_count = 3,    //一级菜单只有三项
    .cursor = 0,        //初始选中0
    .is_editing =0      //初始为
};



/*  顶部清屏 */
void Clear_top(lcdxx_dev * dev,uint16_t color)
{
     lcdxx_dma_sync_area_fill(dev,start_x,top_start_y,end_x,top_end_y,color);
}

/*  中部清屏 */
void Clear_middle(lcdxx_dev *dev,uint16_t color)
{
    lcdxx_dma_sync_area_fill(dev,start_x,middle_start_y,end_x,middle_end_y,color);
}

/*  底部清屏 */
void Clear_bottom(lcdxx_dev * dev,uint16_t color)
{
     lcdxx_dma_sync_area_fill(dev,start_x,bottom_start_y,end_x,bottom_end_y,color);
}

extern ds1302_t ds1302_one;
void top_update(lcdxx_dev * dev)
{
    sprintf(lcd_label[0], "系统状态  %02d:%02d:%02d",ds1302_one.time_data.hour,ds1302_one.time_data.min,ds1302_one.time_data.sec);
     lcdxx_show_text(dev, 6, 4, lcd_label[0], BLACK, WHITE);
}


void middle_update(lcdxx_dev *dev)
{
// 情况 1：在主界面，画你的 5 行监控数据
    if (UI_Content.cur_menu == sys_main)
    {
        sprintf(lcd_label[1], "Node1:正常");
        sprintf(lcd_label[2], "tem:27c hem:61%%");
        sprintf(lcd_label[3], "Node2:正常");
        sprintf(lcd_label[4], "tem:42c fan:70%%");
        sprintf(lcd_label[5], "CAN:正常");
 
        // 中间 5 行数据 (Y = 24, 40, 56, 72, 88)
        for (uint8_t i = 1; i <= 5; i++) {
            uint16_t y = 24 + (i - 1) * 16;
            lcdxx_show_text(dev, 6, y, lcd_label[i], BLACK, WHITE);
        }
       
    }
    // 情况 2：进入了子菜单（比如“节点”里面），画垂直列表选项
    else
    {
        for (uint8_t i = 0; i < UI_Content.item_count; i++)
        {
            uint16_t y = 24 + i * 16;
            const char *text = UI_Content.cur_menu[i].title;

            if (i == UI_Content.cursor) {
                // 选中的那一行：反色白字黑底
                lcdxx_show_text(dev, 6, y, text, WHITE, BLACK);
            } else {
                // 其他行：常规黑字白底
                lcdxx_show_text(dev, 6, y, text, BLACK, WHITE);
            }
        }
    }
}

// 底部三个选项在屏幕上的固定起始 X 坐标
static const uint16_t tab_x[3] = { 6, 78, 124 };

void bottom_update(lcdxx_dev *dev)
{
    if(UI_Content.cur_menu == sys_main)
    {
        for(uint8_t i=0;i<3;i++)
        {
            const char *text = sys_main[i].title;
            if(i==UI_Content.cursor)
            {
               // 当前光标选中的项：白字黑底（高亮）
                lcdxx_show_text(dev, tab_x[i], 108, text, WHITE, BLACK);
            }
            else {
                // 没有选中的项：黑字白底（普通）
                lcdxx_show_text(dev, tab_x[i], 108, text, BLACK, WHITE);
            }
        }
    }
    else {
            lcdxx_show_text(dev, 6, 108, "旋转选择  长按返回", BLACK, WHITE);
    }
}


//旋转事件的处理
void EC11_On_Rotate(lcdxx_dev *dev, int8_t dir) // dir: +1 (顺时针), -1 (逆时针)
{
    // 光标循环累加/递减
    UI_Content.cursor = (UI_Content.cursor + dir + UI_Content.item_count) % UI_Content.item_count;

    if (UI_Content.cur_menu == sys_main)
    {
        // 主界面：转旋钮只让底部的 3 个 Tab 切换高亮！中间 5 行数据不动
        
        bottom_update(dev);
    }
    else
    {
        // 子菜单：转旋钮只在中间列表中上下移动高亮行
        middle_update(dev);
    }
}


void EC11_On_Click(lcdxx_dev *dev)
{
    // 取出当前选中的菜单项
    const menu_item_t *selected = &UI_Content.cur_menu[UI_Content.cursor];

    // 如果选中的是一个可以展开的子菜单（比如当前停在“节点”上并按下）
    if (selected->type == Item_SubMenu && selected->children != NULL)
    {
        // 1. 切换指针到子菜单
        UI_Content.cur_menu   = selected->children;  // 指向 node_sub_menu
        UI_Content.item_count = selected->child_count;// 项数变为 2
        UI_Content.cursor     = 0;                   // 子菜单光标默认停在第 0 行

        // 2. 清空并重绘中间和底部！
        Clear_middle(dev, WHITE);
        middle_update(dev);    // 中间刷出：Node1详情、Node2详情

        Clear_bottom(dev, WHITE);
        bottom_update(dev);    // 底部刷出：旋转选择 长按返回
    }
}


void EC11_On_Long_Press(lcdxx_dev *dev)
{
    // 如果不在主菜单，长按就退回主菜单
    if (UI_Content.cur_menu != sys_main)
    {
        UI_Content.cur_menu   = sys_main;
        UI_Content.item_count = 3;
        UI_Content.cursor     = 0;

        Clear_middle(dev, WHITE);
        middle_update(dev);    // 中间重新刷回 5 行监控看板

        Clear_bottom(dev, WHITE);
        bottom_update(dev);    // 底部重新刷回 3 个 Tab
    }
}

void UI_HandleEc11Event(lcdxx_dev *dev, uint8_t event)
{
    switch (event)
    {
        case cw:
            EC11_On_Rotate(dev, 1);  // 顺时针，步进 +1
            break;

        case ccw:
            EC11_On_Rotate(dev, -1); // 逆时针，步进 -1
            break;

        case single_click:
            EC11_On_Click(dev);      // 单击进入
            break;

        
        case long_press:
            EC11_On_Long_Press(dev); // 长按返回
            break;

        default:
            break;
    }
}



void UI_Init(lcdxx_dev *dev)
{
    // 1. 全屏刷白底（整个系统生命周期只全刷这一次）
    Clear_middle(dev, WHITE);
    Clear_top(dev, WHITE);
    Clear_bottom(dev, WHITE);

    // 绘制外边框（向内收缩2像素，确保肉眼完整可见）
    // 顶横线 & 底横线
    lcdxx_draw_line(dev, 2, 157, 2,   2,   BLUE);
    lcdxx_draw_line(dev, 2, 157, 125, 125, BLUE);
    // 左竖线 & 右竖线
    lcdxx_draw_line(dev, 2,   2,   2, 125, BLUE);
    lcdxx_draw_line(dev, 157, 157, 2, 125, BLUE);
    // 3. 绘制区域分割横线
    lcdxx_draw_line(dev, 3, 156, 21,  21,  BLUE); // 顶部分割线 (Y=21)
    lcdxx_draw_line(dev, 3, 156, 106, 106, BLUE); // 底部分割线 (Y=106)

    // 3. 初始状态复位
    UI_Content.cur_menu   = sys_main;
    UI_Content.item_count = 3;
    UI_Content.cursor     = 0;

    // 4. 初次画出三个区域
    top_update(dev);       // 顶部：画出系统状态和初始时间
    middle_update(dev);    // 中部：画出初始 5 行数据
    bottom_update(dev);    // 底部：画出 3 个 Tab（高亮第 0 项）
}


/*
    用于动态刷新
*/
void UI_Periodic_Update(lcdxx_dev *dev)
{
    // 1. 顶部 RTC 时间永远要更新走时
    top_update(dev);

    // 2. 只有当前停留在【主看板】状态时，中间区域才需要更新温度传感器读数！
    // 如果用户已经点进了子菜单列表，中间正在显示菜单选项，绝不能把菜单冲掉！
    if (UI_Content.cur_menu == sys_main)
    {
        // 重新格式化传感器数据（这里替换成你的实际传感器变量）
        sprintf(lcd_label[1], "Node1:正常");
        sprintf(lcd_label[2], "tem:%dc hem:%d%%",12, 32);
        sprintf(lcd_label[3], "Node2:正常");
        sprintf(lcd_label[4], "tem:%dc fan:%d%%",43, 34);
        sprintf(lcd_label[5], "CAN:正常");

        // 直接覆盖打印（注意：不调用 Clear_middle，纯文字覆盖打印绝不闪烁）
        for (uint8_t i = 1; i <= 5; i++) {
            uint16_t y = 24 + (i - 1) * 16;
            lcdxx_show_text(dev, 6, y, lcd_label[i], BLACK, WHITE);
        }
    }
}


/*
# ST7735 三区域轻量 UI 架构设计

## 1. 视口规格
- 屏幕: 160x128 ST7735
- Top: Y 3~20 (定时器驱动, RTC)
- Middle: Y 22~105 (状态机驱动, 看板/列表双态)
- Bottom: Y 107~124 (事件驱动, Tab/提示)
- 分割线: Y=21, Y=106 (静态保留, 局部刷新不破坏)

## 2. 状态机与光标流向
- `UI_Content.cur_menu == sys_main`: 处于主看板态，Middle 刷监控数据，Bottom 刷横向 Tab。
- `UI_Content.cur_menu != sys_main`: 处于子列表态，Middle 刷纵向菜单，Bottom 刷操作提示。
- 旋转 (CW/CCW): 仅计算 `cursor = (cursor + dir) % count`，局部重绘焦点。
- 单击 (Click): 检查 `Item_SubMenu`，指针指向 `children`，清空中下区并重绘。
- 长按 (Long Press): 恢复 `cur_menu = sys_main`，重绘主看板。

## 3. 防闪烁策略
- 局部清屏: 仅在切页面时通过 DMA 同步填充 Middle 和 Bottom。
- 动态数据: 500ms 周期刷新直接覆写文本，不擦除背景

*/