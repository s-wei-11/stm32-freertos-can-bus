#include "lcdxx_driver.h"
#include "menu.h"
#include "ds1302.h"
#include <stdint.h>
#include <stdio.h>
#include "ecode.h"
#include "stm32f407xx.h"
#include "stm32f4xx_hal_def.h"
#include "stm32f4xx_hal_gpio.h"
#include "stdlib.h"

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


void led_con()
{
    HAL_GPIO_TogglePin(GPIOE, GPIO_PIN_12|GPIO_PIN_10|GPIO_PIN_8);
}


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

//日志二级菜单
menu_item_t log_sub[]=
{
    {
        .title = "Abnormal_Log",
        .type  = Item_Action,
        .action = NULL,
        .parent = sys_main,
        .parent_count = 3,
        .children = NULL,
        .child_count = 0
    }
    // {
    //     .title       = "查看异常记录",
    //     .type        = Item_SubMenu,   // 子菜单类型：点进去看 5 行卡片
    //     .children    = log_card_page,  // 指向卡片页标识
    //     .child_count = 1               // 实际条数由 g_log_count 动态决定
    // },
    // {
    //     .title       = "Node1人工恢复",
    //     .type        = Item_Action,    // 动作类型：单击直接执行恢复函数
    //     .action      = Action_Recover_Node1,
    //     .children    = NULL,
    //     .child_count = 0
    // },
    // {
    //     .title       = "Node2人工恢复",
    //     .type        = Item_Action,    // 动作类型：单击直接执行恢复函数
    //     .action      = Action_Recover_Node2,
    //     .children    = NULL,
    //     .child_count = 0
    // }
};




//下面有目录时 就需要用Item_Submenu
//节点下的二级菜单
menu_item_t node_sub[] ={
{
        .title = "节点1详情",        //
        .type  = Item_SubMenu,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        //父节点只用在首元素赋值即可
        .parent = sys_main,         //当前为二级菜单 指向一级菜单
        .parent_count = 3,
        .children = node1_detail,
        .child_count = 1
    },
    {
        .title = "节点2详情",
        .type  = Item_SubMenu,
        .action = NULL,
        .children = node2_detail,
        .child_count = 1
    },
    {
        .title = "节点1参数",        
        .type  = Item_SubMenu,      
        .action = NULL,             
        .children = node1_param,
        .child_count = 8
    },
    {
        .title = "节点2参数",
        .type  = Item_SubMenu,
        .action = NULL,
        .children = node2_param,
        .child_count = 5
    }
};






//node1 节点详情 三级菜单
menu_item_t node1_detail[]=
{
    {
        .title = "人工控制",        //
        .type  = Item_SubMenu,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .parent = node_sub,
        .parent_count = 4,
        .children = node1_control,
        .child_count = 3
    }
};

//node2 节点详情 三级菜单
menu_item_t node2_detail[]=
{
    {
        .title = "人工控制",        //
        .type  = Item_SubMenu,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .parent = node_sub,
        .parent_count = 4,
        .children = node2_control,
        .child_count = 4
    }
};

//node1参数             //温度 -上  下 | 湿度 上 - 下  | 光照   | 无人  |延时   
//int16_t node1_param_con[]={30,40,40,40,23,43,6};   // ← 原值保留：退回时把下面那行注释掉、这行放开即可
                                                        // 笔记：原值是 温度上限30 < 温度下限40，上下限被填反（上限必须 > 下限）
int16_t node1_param_con[]={40,30,40,40,23,43,6};     // 修正：只调换前两位（温度上40 / 温度下30），其余 湿度上/下、光照、无人、延时 保持不变
//node1 节点参数 三级菜单
menu_item_t node1_param[]=
{
    {
        .title = "温度上限",        
        .type  = Item_Param_int,       // 到底了，执行动作或显示详情
        .action = NULL,             
        .parent = node_sub,     //父节点
        .parent_count = 4,      //父节点目录数
        .children = NULL,
        .child_count = 0,
        //值限制
        .step = 5,
        .min_val = 0,
        .max_val =100,
        .param_ptr = &node1_param_con[0]

    },
    {
        .title = "温度下限",        
        .type  = Item_Param_int,       
        .action = NULL,             
        .children = NULL,
        .child_count = 0,
                //值限制
        .step = 5,
        .min_val = 0,
        .max_val =100,
        .param_ptr = &node1_param_con[1]
    },
    {
        .title = "湿度上限",        
        .type  = Item_Param_int,      
        .action = NULL,            
        .children = NULL,
        .child_count = 0,
                //值限制
        .step = 5,
        .min_val = 0,
        .max_val =100,
        .param_ptr = &node1_param_con[2]
    },
    {
        .title = "湿度下限",        
        .type  = Item_Param_int,       
        .action = NULL,            
        .children = NULL,
        .child_count = 0,
                //值限制
        .step = 5,
        .min_val = 0,
        .max_val =100,
        .param_ptr = &node1_param_con[3]
    },
    {
        .title = "光照目标值",       
        .type  = Item_Param_int,       
        .action = NULL,             
        .children = NULL,
        .child_count = 0,
                //值限制
        .step = 5,
        .min_val = 0,
        .max_val =100,
        .param_ptr = &node1_param_con[4]
    },
    {
        .title = "无人超时-时间",        
        .type  = Item_Param_int,       
        .action = NULL,            
        .children = NULL,
        .child_count = 0,
        //值限制
        .step = 2,              //单位为min
        .min_val = 0,
        .max_val =100,
        .param_ptr = &node1_param_con[5]
    }
    ,
    {
        .title = "自动关灯延时",        
        .type  = Item_Param_int,      
        .action = NULL,            
        .children = NULL,
        .child_count = 0,
                //值限制
        .step = 2,
        .min_val = 0,
        .max_val =100,
        .param_ptr = &node1_param_con[6]
    },
    {
        .title = "下发指令",        //
        .type  = Item_Action,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .children = NULL,
        .child_count = 0
    }
};


//node2 节点参数 三级菜单
menu_item_t node2_param[]=
{
    {
        .title = "温度一级阈值",        //
        .type  = Item_Action,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .parent = node_sub,
        .parent_count = 4,
        .children = NULL,
        .child_count = 0
    },
    {
        .title = "温度二级阈值",        //
        .type  = Item_Action,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .children = NULL,
        .child_count = 0
    },
    {
        .title = "温度三级阈值",        //
        .type  = Item_Action,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .children = NULL,
        .child_count = 0
    },
    {
        .title = "二级超时-时间",        //
        .type  = Item_Action,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .children = NULL,
        .child_count = 0
    },
    {
        .title = "三级超时-时间",        //
        .type  = Item_Action,       // 到底了，执行动作或显示详情
        .action = led_con,             // 以后绑定具体的展示函数
        .children = NULL,
        .child_count = 0
    }
};
                   
int16_t node1_cont_p[2]={0,0}; //模式 模式为0/1 手动/自动  灯光 灯光为0-100%
//node1 节点详情-控制   四级菜单
menu_item_t node1_control[]=        //使用前需要先调整为手动模式+下发指令；然后才能控制 + 加下发指令 -> 事后也需要下发指令 恢复自动模式
{                                   //可以在底部显示当前模式
    {                           
        .title = "模式",        //
        .type  = Item_Param_int,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .parent = node1_detail,
        .parent_count = 1,
        .children = NULL,
        .child_count = 0,
        .param_ptr = &node1_cont_p[0],
        .min_val =0,        //自动
        .max_val =1,        //手动
        .step = 1
    },
    {
        .title = "灯光",        //
        .type  = Item_Param_int,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .children = NULL,
        .child_count = 0,

        .param_ptr = &node1_cont_p[1],
        .min_val =0,
        .max_val =100,
        .step = 10
    },
    {
        .title = "下发指令",        //
        .type  = Item_Action,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .children = NULL,
        .child_count = 0
    }
};


//node2 节点详情-控制   四级菜单
//node2控制参数
int16_t node2_cont_p[3]={0,0,0};//模式 模式为0/1 手动/自动  
menu_item_t node2_control[]=
{
    {                           
        .title = "模式",        //
        .type  = Item_Param_int,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .parent = node2_detail,
        .parent_count = 1,
        .children = NULL,
        .child_count = 0,
        .param_ptr = &node2_cont_p[0],
        .min_val =0,        //自动
        .max_val =1,        //手动
        .step = 1
    },
    {
        .title = "风扇",        //
        .type  = Item_Param_int,       
        .action = NULL,            
        .children = NULL,
        .child_count = 0,

        .param_ptr = &node2_cont_p[1],
        .min_val =0,
        .max_val =100,
        .step = 10
    },
    {
        .title = "百页窗",        //百叶窗居于本地雨水-最高优先级;  - 要考虑下发失败后界面显示问题
        .type  = Item_Param_int,      
        .action = NULL,             
        .children = NULL,
        .child_count = 0,

        .param_ptr = &node2_cont_p[2],
        .min_val =0,
        .max_val =100,
        .step = 20
    },
    {
        .title = "下发指令",        //
        .type  = Item_Action,       // 到底了，执行动作或显示详情
        .action = NULL,             // 以后绑定具体的展示函数
        .children = NULL,
        .child_count = 0
    }
};

/*  全局UI链接管理  */
UI_Manage_t UI_Content ={
    .cur_menu = sys_main,
    .item_count = 3,    //一级菜单只有三项
    .cursor = 0,        //初始选中0
    .is_editing =0      //初始为0 在菜单项没有被单击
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

// 根据当前所在的菜单数组指针，安全返回顶部标题字符串
static const char* Get_Current_Page_Title(const menu_item_t *menu)
{
    if (menu == sys_main)     return "系统状态";
    if (menu == node_sub)     return "节点列表";
    if (menu == log_sub)      return "异常日志";
    if (menu == node1_detail) return "Node1详情";
    if (menu == node2_detail) return "Node2详情";
    if (menu == node1_param)  return "Node1参数";
    if (menu == node2_param)  return "Node2参数";
    if (menu == node1_control || menu == node2_control) return "人工控制";
    return "系统监控";
}

void top_update(lcdxx_dev * dev)
{
    const char *page_title = Get_Current_Page_Title(UI_Content.cur_menu);

    // 注意：%-9s 表示左对齐占9个字符宽，防止长标题切回短标题时留下文字残影
    snprintf(lcd_label[0], sizeof(lcd_label[0]), "%-9s %02d:%02d:%02d", 
             page_title, 
             ds1302_one.time_data.hour, 
             ds1302_one.time_data.min, 
             ds1302_one.time_data.sec);

    lcdxx_show_text(dev, 6, 4, lcd_label[0], BLACK, WHITE);
}

/*
    滑动窗口算法
    row行 = cur_menu [ win_top + row]
*/
void update_window_offset()
{
    if(UI_Content.item_count <= middle_row_count)
    {
        UI_Content.win_top = 0;
        return;
    }

    if (UI_Content.cursor < UI_Content.win_top) {
        UI_Content.win_top = UI_Content.cursor; //更新顶部的值
    }
    else if(UI_Content.cursor >= UI_Content.win_top + middle_row_count) //如果游标小于等于 屏幕最多显示行；游标不会大于等于win_top+row_count
    {
        //屏幕显示5行 总菜单6行 但游标索引只能 0-5  当等于5时 win_top= 5-5+1 = 1； 也就是 五行为 1~5
        UI_Content.win_top = UI_Content.cursor - middle_row_count + 1;
    }
}


// 判断当前页面是不是“看板形态”（中间看数据，底部是菜单）
uint8_t Is_Dashboard_Page(const menu_item_t *menu)
{
    if (menu == sys_main || menu == node1_detail || menu == node2_detail) {
        return 1; // 是看板页：底部显示菜单按钮，中间显示监控文本
    }
    return 0;     // 是列表页：中间显示滚动菜单/参数，底部显示提示
}



/* 把 3 个看板页(sys_main / node1_detail / node2_detail)的 5 行监控数据格式化到 lcd_label[1..5]
   笔记：原来 middle_update 与 UI_Periodic_Update 各写一份、页面判断口径还不一致，
        这里抽成一份两处共用，以后加看板页只改这一处。
   数字用 %3d 固定宽度，是为了防止 "hem:100%"→"hem:61%" 这种变短时留下残影。 */
static void Format_Dashboard_Data(void)
{
    if (UI_Content.cur_menu == node1_detail)
    {
        snprintf(lcd_label[1], sizeof(lcd_label[1]), "Node1:正常");
        snprintf(lcd_label[2], sizeof(lcd_label[2]), "tem:%3dc hem:%3d%%", 27, 61);
        snprintf(lcd_label[3], sizeof(lcd_label[3]), "LUX: 150 lx");
        snprintf(lcd_label[4], sizeof(lcd_label[4]), "状态: nobody");
        snprintf(lcd_label[5], sizeof(lcd_label[5]), "CAN:正常");
    }
    else if (UI_Content.cur_menu == node2_detail)
    {
        snprintf(lcd_label[1], sizeof(lcd_label[1]), "Node2:正常");
        snprintf(lcd_label[2], sizeof(lcd_label[2]), "tem:%3dc hem:%3d%%", 27, 61);
        snprintf(lcd_label[3], sizeof(lcd_label[3]), "Fan:%3d%%", 50);
        snprintf(lcd_label[4], sizeof(lcd_label[4]), "天气: sun/rain");
        snprintf(lcd_label[5], sizeof(lcd_label[5]), "CAN:正常");
    }
    else // sys_main（及其它未列出的看板页）
    {
        snprintf(lcd_label[1], sizeof(lcd_label[1]), "Node1:正常");
        snprintf(lcd_label[2], sizeof(lcd_label[2]), "tem:%3dc hem:%3d%%", 27, 61);
        snprintf(lcd_label[3], sizeof(lcd_label[3]), "Node2:正常");
        snprintf(lcd_label[4], sizeof(lcd_label[4]), "tem:%3dc fan:%3d%%", 42, 70);
        snprintf(lcd_label[5], sizeof(lcd_label[5]), "CAN:正常");
    }
}

void middle_update(lcdxx_dev *dev)
{
    // ==================== 情况 1：看板监控状态 ====================
    uint8_t is_dashboard = Is_Dashboard_Page(UI_Content.cur_menu);
    if (is_dashboard)
    {
                // ★ 数据格式化统一走 Format_Dashboard_Data()（笔记：原来这里内联一大段 if/else，已抽出）
        Format_Dashboard_Data();


        // 绘制中间 5 行监控数据 (Y = 24, 40, 56, 72, 88)
        for (uint8_t i = 1; i <= 5; i++) {
            uint16_t y = 24 + (i - 1) * 16;
            // 刷一行白底再写字，防止 "100%" 变 "0%" 时留下残影
            lcdxx_dma_sync_area_fill(dev, 4, y, 155, y + 15, WHITE);
            lcdxx_show_text(dev, 6, y, lcd_label[i], BLACK, WHITE);
        }
    }
    // ==================== 情况 2：垂直列表与调参子菜单 ====================
    else 
    {
        uint8_t valid_rows = (UI_Content.item_count < middle_row_count) ? UI_Content.item_count : middle_row_count;

        for (uint8_t row = 0; row < valid_rows; row++)
        {
            uint8_t actual_idx = UI_Content.win_top + row;
            uint16_t y = 24 + row * 16;

            const menu_item_t *item = &UI_Content.cur_menu[actual_idx];
            const char *title = item->title;

            // 1. 先把当前行整条刷白，彻底清除上一帧的残留
            lcdxx_dma_sync_area_fill(dev, 4, y, 155, y + 15, WHITE);

                        // 2. 判断当前行是不是【参数调节项】
            // ★ 加 param_ptr 非空判断：笔记——声明了 Item_Param_int 却忘填 param_ptr 时会解引用 NULL 跑飞
            if (item->type == Item_Param_int && item->param_ptr != NULL)
            {
                char param_label[12] = {0}; // 放在循环内部，每次自动清零！

                // 取出对应的参数值（用你数组 node1_param_con[actual_idx]，或者指针 *(item->param_ptr)）
                int16_t val = *((int16_t*)(item->param_ptr)); 
                if (actual_idx == UI_Content.cursor) // 当前行被光标选中
                {
                    if (UI_Content.is_editing == 0)
                    {
                        // 【状态 A：光标停在该行，未进入调参】 -> 左侧标题黑底白字高亮，右侧数值常规
                        sprintf(param_label, "[%d]", val);
                        lcdxx_show_text(dev, 6,   y, title,       WHITE, BLACK); // 左侧高亮
                        lcdxx_show_text(dev, 121-8, y, param_label, BLACK, WHITE); // 右侧常规（固定在 X=105）
                    }
                    else
                    {
                        // 【状态 B：已单击进入调参】 -> 左侧标题恢复常规，右侧数值变成 <val> 且黑底白字高亮！
                        sprintf(param_label, "<%d>", val);
                        lcdxx_show_text(dev, 6,   y, title,       BLACK, WHITE); // 左侧常规
                        lcdxx_show_text(dev, 121-8, y, param_label, WHITE, BLACK); // 右侧高亮！
                    }
                }
                else // 当前行未被选中
                {
                    sprintf(param_label, "[%d]", val);
                    lcdxx_show_text(dev, 6,   y, title,       BLACK, WHITE);
                    lcdxx_show_text(dev, 121-8, y, param_label, BLACK, WHITE);
                }
            }
            // 3. 如果当前行是【普通菜单项 / 动作项】（没有右侧参数）
            else
            {
                if (actual_idx == UI_Content.cursor)
                {
                    // 选中：整条刷黑底，或者仅文字白字黑底高亮
                    //lcdxx_dma_sync_area_fill(dev, 4, y, 155, y + 15, BLACK);
                    lcdxx_show_text(dev, 6, y, title, WHITE, BLACK);
                }
                else
                {
                    // 未选中：常规黑字白底
                    lcdxx_show_text(dev, 6, y, title, BLACK, WHITE);
                }
            }
        }
    }
}

// 底部三个选项在屏幕上的固定起始 X 坐标
static const uint16_t tab_x[3] = { 6, 78, 124 };

void bottom_update(lcdxx_dev *dev)
{
    // ==================== 模式 1：主界面横向 3 个 Tab ====================
    uint8_t is_dashboard = Is_Dashboard_Page(UI_Content.cur_menu);
    if (is_dashboard)
    {
        // ★ 修复 1：强制限制底部横向 Tab 最多只画 3 个，彻底杜绝 tab_x[i] 越界死机！
        uint8_t tab_count = (UI_Content.item_count <= 3) ? UI_Content.item_count : 3;

        for (uint8_t i = 0; i < tab_count; i++)
        {
            // ★ 修复 2：读取当前菜单 cur_menu[i].title，而不是写死 sys_main[i].title！
            const char *text = UI_Content.cur_menu[i].title;

            if (i == UI_Content.cursor) {
                lcdxx_show_text(dev, tab_x[i], 108, text, WHITE, BLACK);
            } else {
                lcdxx_show_text(dev, tab_x[i], 108, text, BLACK, WHITE);
            }
        }
    }
    // ==================== 模式 2：调参状态 -> 动态进度条！ ====================
        // ★ 加 类型 + param_ptr 非空 判断：笔记——防止 is_editing 残留、或漏填 param_ptr 时解引用 NULL 跑飞
    else if (UI_Content.is_editing == 1 &&
             UI_Content.cur_menu[UI_Content.cursor].type == Item_Param_int &&
             UI_Content.cur_menu[UI_Content.cursor].param_ptr != NULL)
    {
        const menu_item_t *item = &UI_Content.cur_menu[UI_Content.cursor];
        int16_t val = *((int16_t*)(item->param_ptr));       //这里改过
        int16_t min = item->min_val;
        int16_t max = item->max_val;

        // 1. 进度条外框参数：起点 X=8, 终点 X=108 (总宽 100 像素), Y: 110 ~ 121
        uint16_t bar_x0 = 8, bar_x1 = 108;
        uint16_t bar_y0 = 110, bar_y1 = 121;
        uint16_t max_fill_w = 96; // 内部有效填充最大宽度 (X: 10 ~ 106)

        // 2. 画出进度条的蓝色外框矩形
        lcdxx_draw_line(dev, bar_x0, bar_x1, bar_y0, bar_y0, BLUE); // 上边
        lcdxx_draw_line(dev, bar_x0, bar_x1, bar_y1, bar_y1, BLUE); // 下边
        lcdxx_draw_line(dev, bar_x0, bar_x0, bar_y0, bar_y1, BLUE); // 左边
        lcdxx_draw_line(dev, bar_x1, bar_x1, bar_y0, bar_y1, BLUE); // 右边

        // 3. 计算当前数值对应的像素宽度 (防止除以 0)
        uint16_t fill_w = 0;
        if (max > min) {
            fill_w = (uint32_t)(val - min) * max_fill_w / (max - min);
        }

        // 4. 差分填充内部：左侧实心进度刷 BLUE，右侧空白区刷 WHITE（自动擦除退格残影）
        if (fill_w > 0) {
            lcdxx_dma_sync_area_fill(dev, bar_x0 + 2, bar_y0 + 2, bar_x0 + 2 + fill_w, bar_y1 - 2, BLUE);
        }
        if (fill_w < max_fill_w) {
            lcdxx_dma_sync_area_fill(dev, bar_x0 + 2 + fill_w, bar_y0 + 2, bar_x1 - 2, bar_y1 - 2, WHITE);
        }

        // 5. 在进度条右侧 (X=114) 实时显示百分比或当前值
        char pct_str[10];
        uint8_t pct = (max > min) ? ((val - min) * 100 / (max - min)) : 0;
        // 使用 %-4s 风格补齐空格，防止 "100%" 变成 "95%" 时残留 "%"
        snprintf(pct_str, sizeof(pct_str), "%3d%%", pct);
        lcdxx_show_text(dev, 114, 108, pct_str, BLACK, WHITE);
    }
        // ==================== 模式 3：普通子菜单浏览 -> 显示页码 [x/x] ====================
    else
    {
        // ★ 页码越界修复 笔记：
        //   原写法从 x=112 起、最长 "[10/10] "=8字符=64px → 112+64=176>160 越界，
        //   会触发 lcdxx_show_text 的换行逻辑 y+=16，写到屏幕外。
        //   改成“右对齐固定 8 字符宽 + 固定起点”：先组串到 tmp，再用 %8s 左侧补空格补齐，
        //   起点 x = 156 - 8*8 = 92，右边缘恒为 156，既不越界也不会因位数变化留残影。
        char tmp[16];
        char info_str[24];
        snprintf(tmp, sizeof(tmp), "[%d/%d]", UI_Content.cursor + 1, UI_Content.item_count);
        snprintf(info_str, sizeof(info_str), "%8s", tmp);
        lcdxx_show_text(dev, 156 - 8 * 8, 108, info_str, BLACK, WHITE);
        // 删除了原来的空串绘制：lcdxx_show_text(dev, 8, 108, "", BLUE, WHITE);
    }
}

/* 统一刷新：顶部 + 中部 + 底部 一整套
   笔记：原来每个事件里都手抄一遍 Clear_x + *_update 五连，重复又容易漏，统一走这里 */
static void Redraw_Page(lcdxx_dev *dev)
{
    Clear_top(dev, WHITE);    top_update(dev);
    Clear_middle(dev, WHITE); middle_update(dev);
    Clear_bottom(dev, WHITE); bottom_update(dev);
}

//旋转事件的处理
//UI_Content.cur_menu 永远是当前菜单组
//UI_Content.cur_menu[UI_Content.cursor]    当前菜单项
void EC11_On_Rotate(lcdxx_dev *dev, int8_t dir) // dir: +1 (顺时针), -1 (逆时针)
{


   const menu_item_t *cur_item = &UI_Content.cur_menu[UI_Content.cursor];

    // 1. 调参模式：锁定游标，增减数值并同步刷新中部数值和底部进度条！
    if (cur_item->type == Item_Param_int && UI_Content.is_editing == 1)
    {
        int16_t *value_c = cur_item->param_ptr;
        int16_t next_val = *value_c + (cur_item->step * dir);

        // ★ 修复：加上上下限保护！
        if (next_val > cur_item->max_val) next_val = cur_item->max_val;
        if (next_val < cur_item->min_val) next_val = cur_item->min_val;
        *value_c = next_val;

        // ★ 修复：必须刷新中部数字和底部进度条！
        middle_update(dev);
        bottom_update(dev);
        return;
    }

    // 光标循环累加/递减
    UI_Content.cursor = (UI_Content.cursor + dir + UI_Content.item_count) % UI_Content.item_count;
    //动态计算光标 窗口起始位置
    update_window_offset(); //要放在游标计算后面

        // ★ 统一用 Is_Dashboard_Page 判断（笔记：原来写死 cur_menu==sys_main，与 bottom/middle_update 的口径不一致，
    //   导致 node1_detail/node2_detail 每次旋转都被多余重绘中间看板）
    //   看板页：中间监控数据不动，只切底部高亮；列表页：中间列表移动高亮 + 底部页码
    if (Is_Dashboard_Page(UI_Content.cur_menu))
    {
        bottom_update(dev);
    }
    else
    {
        middle_update(dev);
        bottom_update(dev);     //可以显示底部 - 【底部可以用来做页码显示】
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
        UI_Content.win_top =0;  //进入新菜单 win_top归0
        UI_Content.is_editing = 0; // 确保进入新菜单时不是编辑态

                // 顶部标题 + 中部 + 底部 整套重绘（笔记：抽成 Redraw_Page，消除重复五连）
        Redraw_Page(dev);
    }
    else if(selected->type == Item_Action && selected->action!=NULL)
    {
        selected->action();
    }
    else if (selected->type == Item_Param_int)
    {
        UI_Content.is_editing = (UI_Content.is_editing + 1) % 2;

        // // 如果刚退出编辑态 (1 -> 0)，且绑定了确认回调，立即执行！
        // if (UI_Content.is_editing == 0 && selected->action != NULL) {
        //     selected->action();
        // }

        // ★ 切换模式时清空一次底部，让 [x/x] 和 进度条 干净切换
        Clear_bottom(dev, WHITE);
        middle_update(dev);
        bottom_update(dev);
    }
}


void EC11_On_Long_Press(lcdxx_dev *dev)
{

    // 如果正在调参，长按优先退出调参状态
    if (UI_Content.is_editing == 1)
    {
        UI_Content.is_editing = 0;
        Clear_bottom(dev, WHITE);
        middle_update(dev);
        bottom_update(dev);
        return;
    }

    const  menu_item_t * parent_menu = UI_Content.cur_menu[0].parent;
    uint8_t parent_count = UI_Content.cur_menu[0].parent_count;
    if(parent_menu != NULL)
    {
        UI_Content.cur_menu = parent_menu;
        UI_Content.item_count = parent_count;
        UI_Content.win_top  = 0;    //返回新菜单时 顶部置0
        UI_Content.cursor = 0;  //返回时默认停留在0
        UI_Content.is_editing = 0;

                Redraw_Page(dev);      // 顶部标题 + 中部 + 底部 整套重绘（笔记：抽成 Redraw_Page）
    }


}



void EC11_On_Double_Press(lcdxx_dev *dev)
{
    // 如果不在主菜单，双击就退回主菜单
    if (UI_Content.cur_menu != sys_main)
    {
                UI_Content.cur_menu   = sys_main;
        UI_Content.item_count = 3;
        UI_Content.cursor     = 0;
        UI_Content.win_top    = 0;   // ★ 补：复位顶部滑动窗口
        UI_Content.is_editing = 0;   // ★ 补：复位编辑态（笔记：原来漏了，双击后 is_editing 仍为1，
                                     //   属潜伏脏状态，将来一旦在非看板分支读 param_ptr=NULL 就会跑飞）

        Redraw_Page(dev);      // 顶部标题 + 中部 + 底部 整套重绘（笔记：抽成 Redraw_Page）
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
        case double_click:
            EC11_On_Double_Press(dev);  //双击回主菜单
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

    // 绘制外边框 + 区域分割线（笔记：与 border_refresh() 完全重复，直接复用，只维护一处）
    border_refresh(dev);
    /* 原来的内联边框代码（已由 border_refresh 替代，保留备查）：
    // 顶横线 & 底横线
    lcdxx_draw_line(dev, 2, 157, 2,   2,   BLUE);
    lcdxx_draw_line(dev, 2, 157, 125, 125, BLUE);
    // 左竖线 & 右竖线
    lcdxx_draw_line(dev, 2,   2,   2, 125, BLUE);
    lcdxx_draw_line(dev, 157, 157, 2, 125, BLUE);
    // 3. 绘制区域分割横线
    lcdxx_draw_line(dev, 3, 156, 21,  21,  BLUE); // 顶部分割线 (Y=21)
    lcdxx_draw_line(dev, 3, 156, 106, 106, BLUE); // 底部分割线 (Y=106)
    */
    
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

        // 2. ★ 修正：只要是【看板页】就更新（sys_main / node1_detail / node2_detail 都算）
    //    笔记——原来写死 cur_menu==sys_main，导致 node1/node2 详情页进来看板再也不刷新，
    //    与 Is_Dashboard_Page() 的口径不一致；这里统一用 Is_Dashboard_Page 判断。
    //    列表页（子菜单）中间显示的是菜单项，绝不能覆盖。
    if (Is_Dashboard_Page(UI_Content.cur_menu))
    {
        // 数据格式化统一走 Format_Dashboard_Data()（和 middle_update 共用同一份逻辑）
        Format_Dashboard_Data();

        // 直接覆盖打印（不调用 Clear_middle，纯文字覆盖打印绝不闪烁）
        // ★ 残影修复：上面已用 %3d 固定宽度，位数变化也不会留下残字（如 hem:100%→hem:61%），无需清底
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


void border_refresh(lcdxx_dev *dev)
{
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
}