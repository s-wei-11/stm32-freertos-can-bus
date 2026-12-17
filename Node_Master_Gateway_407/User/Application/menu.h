#pragma once
/* =============================================================================
 * menu.h — 菜单模块的对外接口（数据结构 + 常量 + 函数声明）
 * -----------------------------------------------------------------------------
 * 这个模块负责 160x128 屏幕上的三块内容：
 *
 *   ┌──────────────────────────────┐  Y 3  ~ 20   顶部：页面标题 + 时钟
 *   │  顶栏                        │
 *   ├──────────────────────────────┤  Y 22 ~ 105  中部：看板数据 / 菜单列表
 *   │  中部                        │
 *   ├──────────────────────────────┤  Y 107~ 124  底部：Tab / 参数编辑器 / 页码
 *   │  底栏                        │
 *   └──────────────────────────────┘
 *
 * 阅读建议：
 *   1. 先看第 2 节的 menu_item_t —— 整个菜单就是由一条条这种记录组成的"表"。
 *   2. 再看第 3 节的 UI_Manage_t —— 运行时只有这一份状态，记录"现在在哪一层"。
 *   3. 最后看第 5 节的函数声明 —— 对外只暴露这几个入口。
 *
 * 依赖关系：
 *   menu.h 只依赖 lcdxx_driver.h（因为函数参数要用 lcdxx_dev）。
 *   菜单数据表定义在 menu_table.c，这里只有声明。
 * ========================================================================== */

#include "lcdxx_driver.h"
#include <stdint.h>

/* =============================================================================
 * 1. 屏幕布局常量
 * -----------------------------------------------------------------------------
 * 屏幕是 160x128（ST7735）。下面这些坐标把屏幕分成三块，并留出 2px 的边框。
 * 所有绘制函数都只在这三个矩形内部画，互不覆盖。
 *
 * 命名里的 X0/X1、Y0/Y1 都是"闭区间"：画的时候包含 X1/Y1 这一行/列。
 * （LCD 驱动的 area_fill / draw_line 也是这样理解的。）
 * ========================================================================== */
#define UI_AREA_X0              (3)     /* 三个区域的左边界 */
#define UI_AREA_X1              (156)   /* 三个区域的右边界 */

#define UI_TOP_Y0               (3)     /* 顶栏上边界 */
#define UI_TOP_Y1               (20)    /* 顶栏下边界 */

#define UI_MIDDLE_Y0            (22)    /* 中部上边界 */
#define UI_MIDDLE_Y1            (105)   /* 中部下边界 */

#define UI_BOTTOM_Y0            (107)   /* 底栏上边界 */
#define UI_BOTTOM_Y1            (124)   /* 底栏下边界 */

#define UI_MIDDLE_ROW_COUNT     (5)     /* 中部列表一次最多显示 5 行 */
#define UI_ROW_HEIGHT           (16)    /* 一行文字的高度（16x16 字模） */
#define UI_ROW_Y0               (24)    /* 中部第一行文字的 y 坐标 */

/* 顶栏内部：标题区固定 0~87，时钟区固定 88~151。
 * 这样不管标题是 2 个汉字还是 5 个汉字，时钟都不会左右跳。 */
#define UI_TITLE_X              (6)     /* 标题起点 */
#define UI_TITLE_AREA_X1        (87)    /* 标题区右边界（超过会被裁掉） */
#define UI_TIME_X               (88)    /* 时钟起点：88 + 8*8 = 152，仍在 156 以内 */

/* 列表行里：标题左边界、右侧数值的固定起点。
 * 数值统一从 113 开始画，右边缘最多到 153，不会压到右边框（157）。 */
#define UI_LIST_TEXT_X          (6)     /* 列表标题起点（没有图标时） */
#define UI_LIST_ICON_X          (6)     /* 图标起点 */
#define UI_LIST_TEXT_WITH_ICON_X (24)   /* 有图标时，标题起点 = 6 + 16 + 2 */
#define UI_VALUE_X              (113)   /* 参数数值起点 */

/* =============================================================================
 * 2. 菜单项：一个结构体就是菜单里的一行
 * -----------------------------------------------------------------------------
 * 整棵菜单树是"只读数据"（const），全部放在 Flash 里，不占 RAM。
 * 每个数组就是一层菜单，父菜单项用 children 指针指向子数组。
 *
 * 举例：
 *   sys_main[1] = { "节点", Item_SubMenu, .children = node_sub, .child_count = 4 }
 *   表示"节点"这一项按下去以后，进入 node_sub 这个数组（4 项）。
 * ========================================================================== */

/* 这一项按下去是什么行为 */
typedef enum {
    Item_SubMenu = 0,   /* 展开下一级菜单（不调用业务函数） */
    Item_Param_int,     /* 可调参数：旋转改值，值存在 param_ptr 指向的 int16_t */
    Item_Action         /* 执行一个动作（如"下发指令"），不进入下一级 */
} item_type_t;

/* 动作回调：菜单项被单击时执行。只用于 Item_Action。 */
typedef void (*menu_action_t)(void);

typedef struct menu_item_t {

    const char *title;          /* 显示在屏幕上的名字（UTF-8，建议不超过 5 个汉字） */

    item_type_t type;           /* 这一项的类型，决定单击后干什么 */

    const struct menu_item_t *children; /* 下一级菜单数组首地址；没有下级就写 NULL */
    uint8_t child_count;        /* 下一级菜单有几项。必须和 children 数组长度一致！
                                 * 本文件用 MENU_COUNT_xxx 宏 + _Static_assert 保证。 */

    menu_action_t action;       /* 单击时调用的函数；没有就写 NULL */

    /* ---- 下面是 Item_Param_int 专用 ---- */
    int16_t *param_ptr;         /* 指向真正保存参数值的那块内存（g_param 里的字段）。
                                 * 必须是 int16_t*，而且是长期存在的变量，不能指向临时变量。 */
    int16_t min_val;            /* 允许的最小值 */
    int16_t max_val;            /* 允许的最大值（必须 > min_val，编辑器要拿它做除数） */
    int16_t step;               /* 旋转一格改变多少（模式开关项用不到） */

    /* ---- 下面是界面显示用的可选字段 ---- */
    const uint8_t *icon;        /* 16x16 图标字模；NULL 表示这一行不画图标 */
    const char *unit;           /* 单位后缀，如 "%"、"c"、"min"；NULL 当空字符串 */
    uint8_t style;              /* 底部参数编辑器的样式，取值见 param_style_t。
                                 * 这里用 uint8_t 而不是枚举，是为了让结构体小一点、省 Flash。 */
    uint8_t is_mode_switch;     /* 1 = 这一项是"模式"开关（自动/手动）。
                                 * 门禁需要知道"哪一项是模式"，否则只能拿标题字符串比较，
                                 * 改个中文名就失效了。普通项填 0。 */
} menu_item_t;

/* =============================================================================
 * 3. 运行时状态：整棵菜单只有一个 UI_Manage_t
 * -----------------------------------------------------------------------------
 * 为什么用"栈"而不是每个菜单项存 parent 指针？
 *   1) 返回时能恢复上一层的"光标位置"和"滚动窗口"，体验更好；
 *   2) 菜单表可以全部是 const，省 RAM；
 *   3) 只需一个固定大小的数组，不用给每个菜单项都加字段。
 * 代价是：栈深度有限（UI_STACK_MAX_DEPTH），进太深就进不去了。
 * ========================================================================== */

#define UI_STACK_MAX_DEPTH      (6)     /* 最多能往下进几层（当前菜单树最深 4 层） */

/* 栈里保存的是"进入子菜单之前"的现场，返回时原样恢复 */
typedef struct {
    const menu_item_t *menu;    /* 上一层的菜单数组首地址 */
    uint8_t item_count;         /* 上一层有几项 */
    int8_t  cursor;             /* 上一层的选中项下标 */
    uint8_t win_top;            /* 上一层的滚动窗口第一行下标 */
} UI_Stack_Frame_t;

typedef struct {
    const menu_item_t *cur_menu; /* 当前层的菜单数组首地址 */
    uint8_t item_count;          /* 当前层有几项 */
    uint8_t win_top;             /* 当前列表从第几项开始显示（滚动窗口） */
    int8_t  cursor;              /* 当前选中第几项（0 开始） */
    uint8_t is_editing;          /* 0 = 导航模式；1 = 正在调参 */

    UI_Stack_Frame_t stack[UI_STACK_MAX_DEPTH]; /* 返回栈 */
    uint8_t cur_stack_depth;     /* 栈里已经存了几层（0 表示在主菜单） */
} UI_Manage_t;

/* =============================================================================
 * 4. 参数编辑器样式 / 下发结果状态
 * ========================================================================== */

/* 底部参数编辑器长什么样 */
typedef enum {
    PARAM_STYLE_BAR = 0,    /* 通用：边框 + 进度条 + 数值(带单位) */
    PARAM_STYLE_TOGGLE,     /* 乒乓开关：自动 / 手动 两态 */
    PARAM_STYLE_BLINDS      /* 百叶窗：按开度点亮叶片 */
} param_style_t;

/* 一条下发指令的生命周期，供 CAN 层回填结果 */

typedef enum {
    SEND_ST_IDLE = 0,   /* 空闲：没有指令在途 */
    SEND_ST_SENDING,    /* 已发出，等节点 ACK（最多 5 秒） */
    SEND_ST_OK,         /* 节点确认成功 */
    SEND_ST_ERR_TIMEOUT,    //下发超时
    SEND_ST_ERR_EEPROM, //  eeprom存储错误
    SEND_ST_ERR_RAIN,   //从节点有雨
    SEND_ST_FAIL        /* 失败：邮箱满 / ACK 超时 / 节点回失败 */
} send_state_t;

/* =============================================================================
 * 5. 对外接口
 * -----------------------------------------------------------------------------
 * 应用层（app_display.c）只调用前三个；CAN 层只调用后两个。
 * 其余函数都是 menu_core.c 内部使用的 static 函数，不在这里声明。
 * ========================================================================== */

/**
 * @brief 初始化菜单界面
 * @param dev 屏幕设备对象
 *
 * 会清屏、画边框、把 UI 状态复位到主菜单，并画出第一帧。
 * 上电后调用一次即可；重复调用也会把状态全部复位（不会残留旧页面）。
 */
void UI_Init(lcdxx_dev *dev);

/**
 * @brief 周期刷新（建议每 500ms 调用一次）
 * @param dev 屏幕设备对象
 *
 * 负责三件事：
 *   1) 给顶部故障横幅 / 底部下发横幅做倒计时；
 *   2) 刷新顶栏时钟；
 *   3) 如果当前是看板页，刷新中间 5 行监控数据。
 * 注意：列表页的中间区域不会被覆盖，否则会把菜单冲掉。
 */
void UI_Periodic_Update(lcdxx_dev *dev);

/**
 * @brief 处理一次 EC11 旋钮事件
 * @param dev   屏幕设备对象
 * @param event 事件类型：cw / ccw / single_click / double_click / long_press
 *
 * 这是菜单的唯一输入入口，内部再分发给旋转、单击、长按、双击处理函数。
 */
void UI_HandleEc11Event(lcdxx_dev *dev, uint8_t event);

/**
 * @brief 回填一条下发指令的结果（可由 CAN 接收中断调用）
 * @param state 取值来自 send_state_t
 *
 * 重要：这个函数可能在中断里执行，所以它只改变量、绝不画屏。
 * 需要重画的时机会置 s_lock_dirty，由 UI_Periodic_Update 统一处理。
 *
 * 已知限制：接口里没有"哪条指令"的信息，menu_core.c 只能根据
 * s_pending_cmd（最后发出的那条指令）来推断。如果同时有多条指令在途，
 * 结果可能对不上。彻底解决需要改成 UI_Commit_Send_State(cmd, state)。
 */
void UI_Commit_Send_State(uint8_t state);

/**
 * @brief 通知 CAN 异常/紧急，顶部显示横幅
 * @param level 0=清除；1=异常；2=紧急
 *
 * 只记录等级和倒计时，真正的绘制在 top_update 里做。
 * 可以在中断里调用。
 */
void UI_Notify_CAN_Fault(uint8_t level);

/**
 * @brief 重画边框和两条分割线
 * @param dev 屏幕设备对象
 *
 * 菜单初始化时调用一次；app_display.c 也会定期调用，用来修复偶发的花屏。
 */
void border_refresh(lcdxx_dev *dev);

/* =============================================================================
 * 6. 全局对象（历史原因对外暴露）
 * -----------------------------------------------------------------------------
 * UI_Content 是唯一的运行时状态，调试时可以直接在 watch 窗口里看它。
 * 但业务代码不应该修改它，所有修改都应通过上面的 UI_* 接口完成。
 * ========================================================================== */
extern UI_Manage_t UI_Content;

/* 菜单文字缓冲区：menu_core.c 只使用 [0]（顶栏）和 [1]~[5]（看板 5 行）。
 * 定义在 function.c（历史原因），所以这里保留 extern；不要在菜单里再定义一份。 */
extern char lcd_label[7][32];

/* =============================================================================
 * 7. 菜单数据表（定义在 menu_table.c，const，放在 Flash）
 * -----------------------------------------------------------------------------
 * 表本身在 menu_table.c；这里只做声明，供 menu_core.c 做指针比较、页面标题判断。
 * 外部模块不应修改这些表。
 *
 * MENU_COUNT_xxx 必须和数组长度一致，menu_table.c 末尾有 _Static_assert 检查。
 * 加菜单项时：改数组 + 改这里的宏，忘了改宏会直接编译失败。
 * ========================================================================== */

#define MENU_COUNT_SYS_MAIN         (3U)
#define MENU_COUNT_LOG_SUB          (1U)
#define MENU_COUNT_NODE_SUB         (4U)
#define MENU_COUNT_NODE_DETAIL      (1U)
#define MENU_COUNT_NODE1_PARAM      (8U)
#define MENU_COUNT_NODE2_PARAM      (7U)
#define MENU_COUNT_NODE1_CONTROL    (3U)
#define MENU_COUNT_NODE2_CONTROL    (4U)

extern const menu_item_t sys_main[];        /* 一级：系统状态 / 节点 / 日志 */
extern const menu_item_t node_sub[];        /* 二级：节点1/2 详情、参数 */
extern const menu_item_t log_sub[];         /* 二级：异常日志 */
extern const menu_item_t node1_detail[];    /* 三级：节点1 详情页（看板） */
extern const menu_item_t node2_detail[];    /* 三级：节点2 详情页（看板） */
extern const menu_item_t node1_param[];     /* 三级：节点1 参数列表 */
extern const menu_item_t node2_param[];     /* 三级：节点2 参数列表 */
extern const menu_item_t node1_control[];   /* 四级：节点1 人工控制 */
extern const menu_item_t node2_control[];   /* 四级：节点2 人工控制 */

/* 菜单表里 Item_Action 用到的动作函数（定义在 menu_core.c）。
 * menu_table.c 要拿它们的地址填进 .action 字段，所以不能是 static。 */
void Action_Send_Node1_Params(void);
void Action_Send_Node1_Control(void);
void Action_Send_Node2_Params(void);
void Action_Send_Node2_Control(void);
