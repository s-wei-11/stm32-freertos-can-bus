/**
 * @file menu_core.c
 * @brief 160x128 菜单界面：菜单数据表 + 页面导航 + 三区渲染 + 下发门禁
 *
 * =============================================================================
 * 这个文件在做什么？
 * -----------------------------------------------------------------------------
 * 屏幕被分成三块（坐标见 menu.h）：
 *
 *     顶栏   ：页面标题 + 时钟，或 CAN 故障横幅
 *     中部   ：看板页显示 5 行监控数据；列表页显示可滚动的菜单
 *     底栏   ：看板页显示横向 Tab；调参时显示编辑器；列表页显示页码
 *
 * 整棵菜单是一张"只读表"（本文件第 5 节），运行时导航只靠 UI_Content
 * 这一份状态（第 6 节）。按键事件进来后，先改 UI_Content，再只重画
 * 受影响的那一块，避免整屏闪烁。
 *
 * =============================================================================
 * 建议的阅读顺序
 * -----------------------------------------------------------------------------
 *   1. menu.h            数据结构：menu_item_t / UI_Manage_t
 *   2. 本文件第 5 节      菜单表：先看 sys_main，再顺着 children 往下看
 *   3. 本文件第 7 节      middle_update / bottom_update：屏幕是怎么画出来的
 *   4. 本文件第 8 节      EC11_On_*：按键是怎么改变状态的
 *   5. 本文件第 4 节      下发/门禁：参数什么时候能改、什么时候不能改
 *
 * =============================================================================
 * 三个"状态"要分清（初学时最容易混）
 * -----------------------------------------------------------------------------
 *   A. 导航状态：cur_menu / cursor / win_top / is_editing / 返回栈
 *   B. 下发状态：IDLE -> SENDING -> OK / FAIL，带 5 秒超时
 *   C. 门禁状态：由"当前页 + 模式值 + 是否 ACK 过"三个事实推导，不单独存
 *
 * =============================================================================
 * 已知限制（本次重构没有改，因为要动 can_app.c / app_display.c）
 * -----------------------------------------------------------------------------
 *   1. UI_Commit_Send_State() 没有"哪条指令"的参数，只能按最后发出的那条猜。
 *   2. CAN 接收回调目前把 FIFO1 的任意一帧都当 ACK（在 can_app.c 里）。
 *   3. 500ms 心跳由 app_display.c 在"队列空闲超时"时调用，连续转旋钮时会停。
 *   4. 参数改完只写 RAM(g_param)，没有调用 Param_Save_To_Flash()。
 *   详见同目录的 README.md。
 * =============================================================================
 */

#include "menu.h"
#include "lcdxx_driver.h"
#include "font.h"           /* ICON_xxx 图标字模 */
#include "ds1302.h"         /* ds1302_t / 时钟数据 */
#include "can_app.h"        /* CanCmd_SendNodeXxx()：下发出口 */
// #include "flash_write.h"    /* g_param：参数真正存放的地方 */
#include "ecode.h"          /* cw / ccw / single_click ... 旋钮事件编号 */
#include "node_param.h"
#include <stdio.h>          /* snprintf */
#include <stdint.h>
#include <string.h>         /* memset */

/* ds1302_one 定义在别的 .c 文件里（function.c 中有声明，这里只用到类型） */
extern ds1302_t ds1302_one;

/* =============================================================================
 * 1. 常量
 * ========================================================================== */

/* 控制页"模式"参数的取值。0=自动，1=手动。 */
#define CONTROL_MODE_AUTO       ((int16_t)0)
#define CONTROL_MODE_MANUAL     ((int16_t)1)

/* 下发横幅 / 故障横幅的倒计时，单位是"心跳次数"（一次心跳 = 500ms）。
 * 注意：心跳是否准时，取决于 app_display.c 的调用方式（见文件头"已知限制"）。 */
#define UI_SEND_TIMEOUT_TICKS   (10U)   /* 等 ACK：10 * 500ms = 5 秒 */
#define UI_SEND_RESULT_TICKS    (4U)    /* 成功/失败提示：4 * 500ms = 2 秒 */

#define UI_FAULT_TICKS          (8U)    /* 故障横幅：8 * 500ms = 4 秒 */

/* 底部 Tab 的固定起点（最多 3 个 Tab） */
#define UI_TAB_COUNT_MAX        (3U)
#define UI_TAB_X0               (6U)
#define UI_TAB_X1               (78U)
#define UI_TAB_X2               (124U)

/* 菜单表长度断言用的小工具 */
#define MENU_ARRAY_SIZE(a)      (sizeof(a) / sizeof((a)[0]))

/* =============================================================================
 * 2. 内部状态
 * -----------------------------------------------------------------------------
 * 这里的变量有两个"写者"：
 *   - UI 任务（EC11_On_* / UI_Periodic_Update）
 *   - CAN 接收中断（UI_Commit_Send_State / UI_Notify_CAN_Fault）
 * 所以都用 volatile，防止编译器优化掉"任务里读、中断里改"的访问。
 *
 * 注意：volatile 只保证"每次都真读内存"，不保证"读-改-写"是原子的。
 * s_send_tick 在任务里做 tick--，中断里可能同时把它改成 4 或 10，
 * 极端情况下会丢一次更新。彻底解决要把中断改成"只投递事件"，
 * 由任务统一处理；这需要改 can_app.c，本次没有动。
 * ========================================================================== */

/* 正在等 ACK 的指令类型：ACK 回来时用它决定解锁哪个节点 */
typedef enum {
    CMD_NONE = 0,   /* 没有指令在途 */
    CMD_N1_PARAM,   /* node1 参数组 */
    CMD_N1_CTRL,    /* node1 控制组（模式 + 灯光） */
    CMD_N2_PARAM,   /* node2 参数组 */
    CMD_N2_CTRL     /* node2 控制组（模式 + 风扇 + 百叶窗） */
} send_cmd_t;

static volatile send_state_t s_send_state = SEND_ST_IDLE; /* 下发状态机的当前状态 */
static volatile uint16_t     s_send_tick  = 0U;           /* 横幅剩余心跳；0=不显示 */

static volatile send_cmd_t   s_pending_cmd = CMD_NONE;    /* 在途指令；单槽，只能记一条 */

/* 1 = 该节点已被 ACK 确认处于手动模式。
 * 注意：这是"一次性确认"，不是持续状态。节点断电重启后 UI 不会知道，
 * 这类问题需要节点周期上报状态帧才能根治。 */

 //这里存的是can回应过；真实的从节点状态；拧动的模式为本地模式 存在 g_param
static volatile uint8_t s_node1_manual_ok = 0U;
static volatile uint8_t s_node2_manual_ok = 0U;

/* 1 = 锁状态刚变化，需要重画中部。CAN 中断只置这个标志，不画屏。 */
static volatile uint8_t s_lock_dirty = 0U;

/* 顶部故障横幅：0=正常，1=异常，2=紧急 */
static volatile uint8_t  s_fault_level = 0U;
static volatile uint16_t s_fault_tick  = 0U;

/* 下面是"缓存"，只在 UI 任务里使用，不需要 volatile。 */

/* 上次画在顶栏的标题指针。相同就不重画，减少闪烁。 */
static const char *s_last_title = NULL;

/* 已画出的故障等级。相同就不重画；0 表示当前没有画横幅。 */
static uint8_t s_fault_drawn = 0U;

/* =============================================================================
 * 3. 内部函数声明
 * -----------------------------------------------------------------------------
 * 先声明、后定义，好处是：读代码时先看到"这个模块有哪些函数"，
 * 也避免"函数定义顺序"影响阅读。所有内部函数都加 static，
 * 表示只在本文件可见（外部链接不到，也不会和别的文件重名）。
 * ========================================================================== */

static uint8_t  Is_Control_Page(const menu_item_t *menu);
static uint8_t  Control_Page_Node(void);
static int16_t  Node_Mode_Value(uint8_t node);
static uint8_t  Node_Manual_Acked(uint8_t node);
static void     Node_Set_Manual_Acked(uint8_t node, uint8_t acked);
static uint8_t  Is_Param_Locked(const menu_item_t *item);
static uint8_t  Is_Mode_Unconfirmed(const menu_item_t *item);
static void     Apply_Send_Result(uint8_t state);
static uint8_t  Send_Is_Busy(void);
static void     Send_Begin(void);

static void     Action_Send_Node1_Params(void);
static void     Action_Send_Node1_Control(void);
static void     Action_Send_Node2_Params(void);
static void     Action_Send_Node2_Control(void);

static const char *Get_Current_Page_Title(const menu_item_t *menu);
static uint8_t  Is_Dashboard_Page(const menu_item_t *menu);
static void     Update_Window_Offset(void);

static uint16_t Utf8_Width(const char *text);
static void     Format_Dashboard_Data(void);

static void     Clear_top(lcdxx_dev *dev, uint16_t color);
static void     Clear_middle(lcdxx_dev *dev, uint16_t color);
static void     Clear_bottom(lcdxx_dev *dev, uint16_t color);

static void     Top_Draw_Title(lcdxx_dev *dev, const char *title);
static void     Top_Draw_Clock(lcdxx_dev *dev);
static void     Top_Draw_Fault(lcdxx_dev *dev);
static void     Top_Update(lcdxx_dev *dev);

static void     Draw_List_Param_Row(lcdxx_dev *dev, const menu_item_t *item,
                                    uint8_t actual_idx, uint16_t y);
static void     Draw_List_Plain_Row(lcdxx_dev *dev, const menu_item_t *item,
                                    uint8_t actual_idx, uint16_t y);
static void     Middle_Update(lcdxx_dev *dev);

static void     Draw_Editor_Toggle(lcdxx_dev *dev, const menu_item_t *item, int16_t value, int16_t min);
static void     Draw_Editor_Blinds(lcdxx_dev *dev, const menu_item_t *item, int16_t value, uint16_t percent);
static void     Draw_Editor_Bar(lcdxx_dev *dev, const menu_item_t *item, int16_t value,
                                const char *unit, uint16_t percent);
static void     Draw_Param_Editor(lcdxx_dev *dev, const menu_item_t *item);

static void     Draw_Send_Banner(lcdxx_dev *dev);
static void     Draw_Dashboard_Tabs(lcdxx_dev *dev);
static void     Draw_Page_Indicator(lcdxx_dev *dev);
static void     Bottom_Update(lcdxx_dev *dev);

static void     Redraw_Page(lcdxx_dev *dev);

/* =============================================================================
 * 4. 下发与"手动解锁"门禁
 * -----------------------------------------------------------------------------
 * 需求回顾：
 *   人工控制页默认是【自动】模式，此时灯光/风扇/百叶窗不许改；
 *   必须先 1) 把模式切到【手动】 2) 按"下发指令"并且节点 ACK 成功，
 *   这些执行器参数才解锁；改完再按一次"下发指令"把新值发下去。
 *
 * 设计原则：
 *   - 只用"模式值 + 是否 ACK"两个事实推导锁状态，不额外存一份"锁"变量，
 *     避免两份状态打架。
 *   - CAN 回调里只改变量、绝不画屏；需要重画时置 s_lock_dirty。
 * ========================================================================== */

/* 当前是不是"人工控制"页（node1_control 或 node2_control） */
static uint8_t Is_Control_Page(const menu_item_t *menu)
{
    return (menu == node1_control || menu == node2_control) ? 1U : 0U;
}

/* 当前页属于哪个节点：1 / 2 / 0（不是控制页） */
static uint8_t Control_Page_Node(void)
{
    if (UI_Content.cur_menu == node1_control) return 1U;
    if (UI_Content.cur_menu == node2_control) return 2U;
    return 0U;
}

/* 读节点的"模式"参数（0=自动，1=手动）。
 * node 只允许 1 或 2，调用前已经判断过。 */
 //本地模式 - 屏幕显示的 【不代表从节点一定是；】
static int16_t Node_Mode_Value(uint8_t node)
{
    return (node == 1U) ? g_param.node1_cont_p[0] : g_param.node2_cont_p[0];
}

/* 读"该节点是否已被 ACK 确认处于手动" */
static uint8_t Node_Manual_Acked(uint8_t node)
{
    return (node == 1U) ? s_node1_manual_ok : s_node2_manual_ok;
}

/* 写"该节点是否已被 ACK 确认处于手动" */
static void Node_Set_Manual_Acked(uint8_t node, uint8_t acked)
{
    if (node == 1U) {
        s_node1_manual_ok = acked;
    } else {
        s_node2_manual_ok = acked;
    }
}

/**
 * @brief 门禁核心：这一项现在能不能改？
 * @param item 当前菜单项
 * @return 1=锁定（不能改），0=可以改
 *
 * 判断顺序很重要，从"最外层"往"最内层"逐条排除：
 *   1) 不在控制页            -> 不限制（参数页照常可以改）
 *   2) 不是参数项            -> 不限制（动作项/子菜单项）
 *   3) 正在下发中            -> 全锁，连"模式"也锁。
 *      否则 ACK 回来时参数可能已经被改掉，解锁判断就对不上了。
 *   4) 这一项是"模式"开关    -> 不锁，否则没法切到手动
 *   5) 当前是自动模式        -> 锁
 *   6) 手动但还没被 ACK 确认 -> 锁
 * 剩下的情况（手动 + 已确认）才解锁。
 */
static uint8_t Is_Param_Locked(const menu_item_t *item)
{
    uint8_t node = Control_Page_Node();

    if (node == 0U) {
        return 0U;                      /* 1) 不是控制页 */
    }
    if (item == NULL || item->type != Item_Param_int) {
        return 0U;                      /* 2) 不是参数项 */
    }
    if (Send_Is_Busy()) {
        return 1U;                      /* 3) 下发中：全锁 */
    }
    if (item->is_mode_switch) {
        return 0U;                      /* 4) 模式项永远可操作 */
    }
    if (Node_Mode_Value(node) == CONTROL_MODE_AUTO) {
        return 1U;                      /* 5) 自动模式：执行器参数锁定 */
    }
    return (Node_Manual_Acked(node) == 0U) ? 1U : 0U; /* 6) 手动但未确认 */
}

/* "模式"项显示用：手动但还没 ACK -> 返回 1，中部画成橙色 "手动*" */
static uint8_t Is_Mode_Unconfirmed(const menu_item_t *item)
{
    uint8_t node = Control_Page_Node();

    if (node == 0U || item == NULL || item->is_mode_switch==0) {
        return 0U;      //!item->is_mode_switch 
    }
    if (Node_Mode_Value(node) == CONTROL_MODE_AUTO) {
        return 0U;
    }
    //到最后一步判断时；肯定处于手动模式；而读取manual—ok 如果时自动；则一定是处于修改未下发
    return (Node_Manual_Acked(node) == 0U) ? 1U : 0U;       //读取状态机的 值；只有成功下发后 才会将状态机的值写入“真实的变量中”
}

/**
 * @brief 下发结果回填：决定解锁还是锁回
 * @param state SEND_ST_OK / SEND_ST_FAIL
 *
 * 只有"控制指令 + ACK 成功 + 当前是手动"才解锁；
 * 自动模式成功、任何失败（邮箱满、ACK 超时）一律锁回，
 * 强制用户重新走一遍"切手动 -> 下发 -> 再改 -> 再下发"。
 *
 * 注意：这个函数可能在 CAN 中断里执行，所以只改变量、不画屏。
 * 重画由 s_lock_dirty 通知 UI_Periodic_Update。
 */
static void Apply_Send_Result(uint8_t state)                //重点就是根据填入的can接收状态 修改manual—ok 用于判断当前从节点具体模式
{
    uint8_t node = 0U;

    if (s_pending_cmd == CMD_N1_CTRL) {
        node = 1U;
    } else if (s_pending_cmd == CMD_N2_CTRL) {
        node = 2U;
    }

    if (node != 0U) {
        uint8_t unlock = 0U;            //初始锁住  也是0 也是自动模式

        if (state == SEND_ST_OK && Node_Mode_Value(node) == CONTROL_MODE_MANUAL)    //下发成功+当前模式确实为“手动”
        {
            unlock = 1U;
        }
        if (Node_Manual_Acked(node) != unlock) //
        {
            /*      value       unlock
                0 - auto        1-unlock     //下发成功 - 上次模式为自动    
                1 - manual      0-lock       //从节点还为1手动  但本地模式下发失败/自动模式下发成功         遗留问题-就是即使本地下发失败-手动也会变为自动（本地参数 为0  实际状态机为0）
            */
            Node_Set_Manual_Acked(node, unlock);
            s_lock_dirty = 1U;      /* 交给 500ms 心跳重画，绝不在这里画屏 */
        }
    }

    s_pending_cmd = CMD_NONE;       /* 一个结果只认一次，防止误解锁 */
}

/* 是否有指令正在等 ACK（横幅还在倒计时） */
static uint8_t Send_Is_Busy(void)
{
    return (s_send_state == SEND_ST_SENDING && s_send_tick > 0U) ? 1U : 0U;
}

/* 开始一次下发：进入"下发中"，5 秒后超时 */
static void Send_Begin(void)
{
    s_send_state = SEND_ST_SENDING;
    s_send_tick  = UI_SEND_TIMEOUT_TICKS;
}

/**
 * @brief 下发结果回填（供 CAN 层调用，可能在中断里）
 * @param state send_state_t
 *
 * 这里额外做了一件事：如果没有指令在途，直接忽略。
 * 因为 can_app.c 目前把 FIFO1 的任意一帧都当 ACK，
 * 不加这个保护的话，空闲时收到普通数据帧也会弹出"下发成功"。
 *
 * 注意：接口里没有"哪条指令"的信息，这是已知缺陷，
 * 彻底修复需要改成 UI_Commit_Send_State(cmd, state)。
 */
void UI_Commit_Send_State(uint8_t state)
{
    if (s_pending_cmd == CMD_NONE) {
        return;                     /* 没有指令在途：迟到的结果直接丢弃 */
    }

    s_send_state = (send_state_t)state;
    s_send_tick  = UI_SEND_RESULT_TICKS;
    Apply_Send_Result(state);
}

/* ---- 菜单动作：真正下发的入口 ----
 * 菜单只调用这里，不直接碰 CAN 细节。以后改协议只动 can_app.c。
 *
 * 每条动作都先登记 s_pending_cmd，再调用 CanCmd_*。
 * 顺序不能反：如果只在"发送成功"分支里登记，那么邮箱满直接判失败时，
 * s_pending_cmd 还是上一条的旧值，会把别的节点误解锁。
 */
static void Action_Send_Node1_Params(void)
{
    if (Send_Is_Busy()) {
        return;                     /* 已有指令在途：忽略重复点击 */
    }

    /* 先登记、先进入"下发中"，再真正写邮箱。
     * 这样即使 ACK 来得非常快（在 CanCmd 返回前就进中断），也不会丢结果。 */
    s_pending_cmd = CMD_N1_PARAM;
    Send_Begin();

    if (!CanCmd_SendNode1Params()) {
        UI_Commit_Send_State(SEND_ST_FAIL);   /* 邮箱满：立即判失败 */
    }
}

static void Action_Send_Node1_Control(void)
{
    if (Send_Is_Busy()) {
        return;
    }

    s_pending_cmd = CMD_N1_CTRL;
    Send_Begin();

    if (!CanCmd_SendNode1Control()) {
        UI_Commit_Send_State(SEND_ST_FAIL);
    }
}

static void Action_Send_Node2_Params(void)
{
    if (Send_Is_Busy()) {
        return;
    }

    s_pending_cmd = CMD_N2_PARAM;
    Send_Begin();

    if (!CanCmd_SendNode2Params()) {
        UI_Commit_Send_State(SEND_ST_FAIL);
    }
}

static void Action_Send_Node2_Control(void)
{
    if (Send_Is_Busy()) {
        return;
    }

    s_pending_cmd = CMD_N2_CTRL;
    Send_Begin();

    if (!CanCmd_SendNode2Control()) {
        UI_Commit_Send_State(SEND_ST_FAIL);
    }
}

/**
 * @brief 通知 CAN 故障，顶部显示横幅
 * @param level 0=清除，1=异常，2=紧急
 *
 * 可能在中断里调用，所以只记录状态，绘制交给 Top_Update。
 */
void UI_Notify_CAN_Fault(uint8_t level)
{
    if (level == 0U) {
        s_fault_level = 0U;
        s_fault_tick  = 0U;         /* 立即清除：Top_Update 会负责把顶栏画回来 */
        return;
    }

    s_fault_level = level;
    s_fault_tick  = UI_FAULT_TICKS;
}

/* =============================================================================
 * 5. 菜单数据表
 * -----------------------------------------------------------------------------
 * 每一层是一个 const 数组，父项用 children 指向子数组。
 * 全部放在 Flash，不占 RAM；运行时只改光标和窗口，不改表。
 *
 * child_count 不要手写魔法数字：先用 MENU_COUNT_xxx 宏定义数量，
 * 文件末尾用 _Static_assert 检查数组长度，这样"加了菜单项忘记改数量"
 * 会在编译期报错，而不是运行到一半越界。
 * ========================================================================== */

#define MENU_COUNT_SYS_MAIN         (3U)
#define MENU_COUNT_LOG_SUB          (1U)
#define MENU_COUNT_NODE_SUB         (4U)
#define MENU_COUNT_NODE_DETAIL      (1U)
#define MENU_COUNT_NODE1_PARAM      (8U)
/* ★ 修改 2026-10：6 → 7。
 *   原因：node2_param[] 新增了"温度滞回阈值"一项（见文件下方同名数组），
 *   项数宏必须跟着改，否则下面那条 _Static_assert 会拦住编译。
 *   注意：这个宏同时被 node_sub[] 里"节点2参数"那一项的 child_count 引用，
 *   所以改一处，二级菜单的下钻就是对的，不用再改别的地方。 */
#define MENU_COUNT_NODE2_PARAM      (7U)
#define MENU_COUNT_NODE1_CONTROL    (3U)
#define MENU_COUNT_NODE2_CONTROL    (4U)

/* ---- 一级菜单：上电后看到的第一屏 ----
 * 三个 Tab：系统状态（停留在看板）/ 节点（展开）/ 日志（展开）
 */
const menu_item_t sys_main[] = {
    {
        .title       = "系统状态",
        .type        = Item_Action,     /* 单击不展开，停留在主看板 */
        .children    = NULL,
        .child_count = 0,
        .action      = NULL,
    },
    {
        .title       = "节点",
        .type        = Item_SubMenu,
        .children    = node_sub,
        .child_count = MENU_COUNT_NODE_SUB,
        .action      = NULL,
    },
    {
        .title       = "日志",
        .type        = Item_SubMenu,
        .children    = log_sub,
        .child_count = MENU_COUNT_LOG_SUB,
        .action      = NULL,
    },
};

/* ---- 日志二级菜单 ---- */
const menu_item_t log_sub[] = {
    {
        .title       = "异常日志记录",
        .type        = Item_Action,     /* TODO: 以后接日志页面 */
        .action      = NULL,
        .icon        = ICON_WARNING,
        .children    = NULL,
        .child_count = 0,
    },
};

/* ---- 节点二级菜单：两个详情页 + 两个参数页 ---- */
const menu_item_t node_sub[] = {
    {
        .title       = "节点1详情",
        .type        = Item_SubMenu,
        .children    = node1_detail,
        .child_count = MENU_COUNT_NODE_DETAIL,
        .action      = NULL,
    },
    {
        .title       = "节点2详情",
        .type        = Item_SubMenu,
        .children    = node2_detail,
        .child_count = MENU_COUNT_NODE_DETAIL,
        .action      = NULL,
    },
    {
        .title       = "节点1参数",
        .type        = Item_SubMenu,
        .children    = node1_param,
        .child_count = MENU_COUNT_NODE1_PARAM,
        .action      = NULL,
    },
    {
        .title       = "节点2参数",
        .type        = Item_SubMenu,
        .children    = node2_param,
        .child_count = MENU_COUNT_NODE2_PARAM,
        .action      = NULL,
    },
};

/* ---- 节点详情页（看板形态：中间显示监控数据，底部显示"人工控制"Tab） ---- */
const menu_item_t node1_detail[] = {
    {
        .title       = "人工控制",
        .type        = Item_SubMenu,
        .children    = node1_control,
        .child_count = MENU_COUNT_NODE1_CONTROL,
        .action      = NULL,
    },
};

const menu_item_t node2_detail[] = {
    {
        .title       = "人工控制",
        .type        = Item_SubMenu,
        .children    = node2_control,
        .child_count = MENU_COUNT_NODE2_CONTROL,
        .action      = NULL,
    },
};

/* ---- 节点1参数（8 项：7 个参数 + 1 个"下发指令"） ----
 * param_ptr 全部指向 g_param（会掉电保存的那一份），不要再指向影子数组，
 * 否则会出现"界面改了参数，下发的还是 0"。
 */
const menu_item_t node1_param[] = {
    {
        .title       = "温度上限",
        .type        = Item_Param_int,
        .children    = NULL,
        .child_count = 0,
        .action      = NULL,
        .step        = 5,
        .min_val     = 0,
        .max_val     = 100,
        .param_ptr   = &g_param.node1_param[0],
        .icon        = ICON_THERMOMETER,
        .unit        = "c",
    },
    {
        .title       = "温度下限",
        .type        = Item_Param_int,
        .children    = NULL,
        .child_count = 0,
        .action      = NULL,
        .step        = 5,
        .min_val     = 0,
        .max_val     = 100,
        .param_ptr   = &g_param.node1_param[1],
        .icon        = ICON_THERMOMETER,
        .unit        = "c",
    },
    {
        .title       = "湿度上限",
        .type        = Item_Param_int,
        .children    = NULL,
        .child_count = 0,
        .action      = NULL,
        .step        = 5,
        .min_val     = 0,
        .max_val     = 100,
        .param_ptr   = &g_param.node1_param[2],
        .icon        = ICON_WATER_DROP,
        .unit        = "%",
    },
    {
        .title       = "湿度下限",
        .type        = Item_Param_int,
        .children    = NULL,
        .child_count = 0,
        .action      = NULL,
        .step        = 5,
        .min_val     = 0,
        .max_val     = 100,
        .param_ptr   = &g_param.node1_param[3],
        .icon        = ICON_WATER_DROP,
        .unit        = "%",
    },
    {
        .title       = "光照目标值",
        .type        = Item_Param_int,
        .children    = NULL,
        .child_count = 0,
        .action      = NULL,
        .step        = 5,
        .min_val     = 0,
        .max_val     = 100,
        .param_ptr   = &g_param.node1_param[4],
        .icon        = ICON_SUN,
        .unit        = "%",
    },
    {
        .title       = "无人超时-时间",
        .type        = Item_Param_int,
        .children    = NULL,
        .child_count = 0,
        .action      = NULL,
        .step        = 2,               /* 单位：min */
        .min_val     = 0,
        .max_val     = 100,
        .param_ptr   = &g_param.node1_param[5],
        .icon        = ICON_HOURGLASS,
        .unit        = "min",
    },
    {
        .title       = "自动关灯延时",
        .type        = Item_Param_int,
        .children    = NULL,
        .child_count = 0,
        .action      = NULL,
        .step        = 2,
        .min_val     = 0,
        .max_val     = 100,
        .param_ptr   = &g_param.node1_param[6],
        .icon        = ICON_CLOCK,
        .unit        = "min",
    },
    {
        .title       = "下发指令",
        .type        = Item_Action,
        .action      = Action_Send_Node1_Params,
        .icon        = ICON_CHECK,
        .children    = NULL,
        .child_count = 0,
    },
};

/* ---- 节点2参数（7 项：6 个阈值 + 1 个"下发指令"） ----
 * ★ 修改 2026-10：原为 6 项（5 阈值 + 下发），新增第 6 个阈值"温度滞回阈值"，
 *   位置放在"下发指令"之前 —— 用户一定是先把阈值调完，再按最后一项下发，
 *   新增项如果放在下发之后，操作动线会别扭。
 */
const menu_item_t node2_param[] = {
    {
        .title       = "温度一级阈值",
        .type        = Item_Param_int,
        .children    = NULL,
        .child_count = 0,
        .action      = NULL,
        .icon        = ICON_THERMOMETER,
        .param_ptr   = &g_param.node2_param[0],
        .min_val     = 0,
        .max_val     = 100,
        .step        = 1,
        .unit        = "c",
        .style       = PARAM_STYLE_BAR,
    },
    {
        .title       = "温度二级阈值",
        .type        = Item_Param_int,
        .children    = NULL,
        .child_count = 0,
        .action      = NULL,
        .icon        = ICON_THERMOMETER,
        .param_ptr   = &g_param.node2_param[1],
        .min_val     = 0,
        .max_val     = 100,
        .step        = 1,
        .unit        = "c",
        .style       = PARAM_STYLE_BAR,
    },
    {
        .title       = "温度三级阈值",
        .type        = Item_Param_int,
        .children    = NULL,
        .child_count = 0,
        .action      = NULL,
        .icon        = ICON_THERMOMETER,
        .param_ptr   = &g_param.node2_param[2],
        .min_val     = 0,
        .max_val     = 100,
        .step        = 1,
        .unit        = "c",
        .style       = PARAM_STYLE_BAR,
    },
    {
        .title       = "二级超时-时间",
        .type        = Item_Param_int,
        .children    = NULL,
        .child_count = 0,
        .action      = NULL,
        .icon        = ICON_HOURGLASS,
        .param_ptr   = &g_param.node2_param[3],
        .min_val     = 0,
        .max_val     = 100,
        .step        = 1,
        .unit        = "min",
        .style       = PARAM_STYLE_BAR,
    },
    {
        .title       = "三级超时-时间",
        .type        = Item_Param_int,
        .children    = NULL,
        .child_count = 0,
        .action      = NULL,
        .icon        = ICON_HOURGLASS,
        .param_ptr   = &g_param.node2_param[4],
        .min_val     = 0,
        .max_val     = 100,
        .step        = 1,
        .unit        = "min",
        .style       = PARAM_STYLE_BAR,
    },
    {
        /* ★ 新增 2026-10：温度滞回阈值
         * 干什么：触发点不变，只把"解除点"往下拉一段，防止温度在阈值附近
         *         来回抖动时设备反复启停。
         *   例：二级阈值 = 60℃，滞回 = 2℃
         *       → 升到 60℃ 进二级，要降到 58℃ 才退出二级。
         * 为什么是 [5]：g_param.node2_param[] 从 5 位扩到 6 位，新值追加在末尾，
         *         前面 0~4 的下标一个都没动 —— 这样其它已经写好下标的代码不受影响。
         * 为什么是 int16_t 存：菜单的 param_ptr 统一是 int16_t*，编辑器按半字读写；
         *         语义上它是 uint8_t（0~255，单位 ℃），打包成 0x121 帧时只占 1 个字节，
         *         对应从节点 node2_threshold.hys_val，两边字节一一对应。
         * 为什么 max=20：滞回值再大就没有物理意义了（也从侧面保证永远落在 1 字节内）。
         * 标题 6 个汉字会超过"图标 + 标题"的宽度预算，Draw_List_Param_Row 里的
         * 宽度判断会自动不画图标，标题仍然完整显示，属预期行为。 */
        .title       = "温度滞回阈值",
        .type        = Item_Param_int,
        .children    = NULL,
        .child_count = 0,
        .action      = NULL,
        .icon        = ICON_THERMOMETER,
        .param_ptr   = &g_param.node2_param[5],
        .min_val     = 0,
        .max_val     = 20,
        .step        = 1,
        .unit        = "c",
        .style       = PARAM_STYLE_BAR,
    },
    {
        .title       = "下发指令",
        .type        = Item_Action,
        .action      = Action_Send_Node2_Params,
        .icon        = ICON_CHECK,
        .children    = NULL,
        .child_count = 0,
    },
    
};

/* ---- 节点1人工控制（四级） ----
 * 进入后默认是自动模式，除"模式"外都锁；切手动 + 下发 + ACK 后才解锁。
 */
const menu_item_t node1_control[] = {
    {
        .title          = "模式",
        .type           = Item_Param_int,
        .action         = NULL,
        .children       = NULL,
        .child_count    = 0,
        .param_ptr      = &g_param.node1_cont_p[0],
        .min_val        = 0,            /* 自动 */
        .max_val        = 1,            /* 手动 */
        .step           = 1,
        .style          = PARAM_STYLE_TOGGLE,
        .is_mode_switch = 1,            /* 门禁永远放行它，否则没法切手动 */
    },
    {
        .title       = "灯光",
        .type        = Item_Param_int,
        .action      = NULL,
        .children    = NULL,
        .child_count = 0,
        .param_ptr   = &g_param.node1_cont_p[1],
        .min_val     = 0,
        .max_val     = 100,
        .step        = 10,
        .icon        = ICON_BULB,
        .unit        = "%",
    },
    {
        .title       = "下发指令",
        .type        = Item_Action,
        .action      = Action_Send_Node1_Control,
        .icon        = ICON_CHECK,
        .children    = NULL,
        .child_count = 0,
    },
};

/* ---- 节点2人工控制（四级） ----
 * 百叶窗要显式指定 PARAM_STYLE_BLINDS（默认是 BAR）。
 */
const menu_item_t node2_control[] = {
    {
        .title          = "模式",
        .type           = Item_Param_int,
        .action         = NULL,
        .children       = NULL,
        .child_count    = 0,
        .param_ptr      = &g_param.node2_cont_p[0],
        .min_val        = 0,
        .max_val        = 1,
        .step           = 1,
        .style          = PARAM_STYLE_TOGGLE,
        .is_mode_switch = 1,
    },
    {
        .title       = "风扇",
        .type        = Item_Param_int,
        .action      = NULL,
        .children    = NULL,
        .child_count = 0,
        .param_ptr   = &g_param.node2_cont_p[1],
        .min_val     = 0,
        .max_val     = 100,
        .step        = 10,
        .icon        = ICON_FAN,
        .unit        = "%",
    },
    {
        .title       = "百页窗",
        .type        = Item_Param_int,
        .action      = NULL,
        .children    = NULL,
        .child_count = 0,
        .param_ptr   = &g_param.node2_cont_p[2],
        .min_val     = 0,
        .max_val     = 100,
        .step        = 20,
        .icon        = ICON_BLINDS,
        .style       = PARAM_STYLE_BLINDS,  /* 按开度画叶片，而不是百分比进度条 */
    },
    {
        .title       = "下发指令",
        .type        = Item_Action,
        .action      = Action_Send_Node2_Control,
        .icon        = ICON_CHECK,
        .children    = NULL,
        .child_count = 0,
    },
};

/* 编译期检查：数组长度必须和宏一致。
 * 如果你加了一项却忘了改 MENU_COUNT_xxx，这里会直接编译失败。 */
_Static_assert(MENU_ARRAY_SIZE(sys_main)           == MENU_COUNT_SYS_MAIN,        "sys_main 项数变了");
_Static_assert(MENU_ARRAY_SIZE(log_sub)            == MENU_COUNT_LOG_SUB,         "log_sub 项数变了");
_Static_assert(MENU_ARRAY_SIZE(node_sub)           == MENU_COUNT_NODE_SUB,        "node_sub 项数变了");
_Static_assert(MENU_ARRAY_SIZE(node1_detail)       == MENU_COUNT_NODE_DETAIL,     "node1_detail 项数变了");
_Static_assert(MENU_ARRAY_SIZE(node2_detail)       == MENU_COUNT_NODE_DETAIL,     "node2_detail 项数变了");
_Static_assert(MENU_ARRAY_SIZE(node1_param)        == MENU_COUNT_NODE1_PARAM,     "node1_param 项数变了");
_Static_assert(MENU_ARRAY_SIZE(node2_param)        == MENU_COUNT_NODE2_PARAM,     "node2_param 项数变了");
_Static_assert(MENU_ARRAY_SIZE(node1_control)      == MENU_COUNT_NODE1_CONTROL,   "node1_control 项数变了");
_Static_assert(MENU_ARRAY_SIZE(node2_control)      == MENU_COUNT_NODE2_CONTROL,   "node2_control 项数变了");

/* =============================================================================
 * 6. 全局 UI 状态
 * -----------------------------------------------------------------------------
 * 整个菜单只有这一份可变状态。把它想成"播放器的当前进度"：
 * 菜单表是碟片（只读），UI_Content 是播放头（可动）。
 * ========================================================================== */
UI_Manage_t UI_Content = {
    .cur_menu     = sys_main,
    .item_count   = MENU_COUNT_SYS_MAIN,
    .win_top      = 0,
    .cursor       = 0,
    .is_editing   = 0,
    .cur_stack_depth = 0,
};

/* =============================================================================
 * 7. 绘制：基础工具
 * ========================================================================== */

/* 顶栏清屏。会同时让"标题缓存"和"故障横幅缓存"失效，
 * 否则清完以后 top_update 会以为已经画过，导致顶栏空白。 */
static void Clear_top(lcdxx_dev *dev, uint16_t color)
{
    lcdxx_dma_sync_area_fill(dev, UI_AREA_X0, UI_TOP_Y0, UI_AREA_X1, UI_TOP_Y1, color);
    s_last_title  = NULL;
    s_fault_drawn = 0U;
}

/* 中部清屏 */
static void Clear_middle(lcdxx_dev *dev, uint16_t color)
{
    lcdxx_dma_sync_area_fill(dev, UI_AREA_X0, UI_MIDDLE_Y0, UI_AREA_X1, UI_MIDDLE_Y1, color);
}

/* 底部清屏 */
static void Clear_bottom(lcdxx_dev *dev, uint16_t color)
{
    lcdxx_dma_sync_area_fill(dev, UI_AREA_X0, UI_BOTTOM_Y0, UI_AREA_X1, UI_BOTTOM_Y1, color);
}

/* 根据当前菜单数组，返回顶栏标题。
 * 这里比较的是"数组首地址"而不是字符串，速度快，也不会因为改名而失效。 */
static const char *Get_Current_Page_Title(const menu_item_t *menu)
{
    if (menu == sys_main)       return "系统状态";
    if (menu == node_sub)       return "节点列表";
    if (menu == log_sub)        return "异常日志";
    if (menu == node1_detail)   return "Node1详情";
    if (menu == node2_detail)   return "Node2详情";
    if (menu == node1_param)    return "Node1参数";
    if (menu == node2_param)    return "Node2参数";
    if (menu == node1_control || menu == node2_control) return "人工控制";
    return "系统监控";          /* 兜底，正常不会走到 */
}

/* 估算 UTF-8 字符串在屏幕上的像素宽度：ASCII 8px，汉字 16px。
 * 只用来决定"图标 + 标题"放不放得下，不需要非常精确。 */
static uint16_t Utf8_Width(const char *text)
{
    uint16_t width = 0U;

    while (*text != '\0') {
        uint8_t c = (uint8_t)(*text);

        if (c < 0x80U) {
            width += 8U;            /* ASCII：1 字节，8px */
            text += 1;
        } else if ((c & 0xE0U) == 0xC0U) {
            width += 8U;            /* 2 字节 UTF-8（如 °）：按半角算 */
            text += 2;
        } else if ((c & 0xF0U) == 0xE0U) {
            width += 16U;           /* 3 字节 UTF-8（常用汉字） */
            text += 3;
        } else {
            width += 16U;           /* 4 字节 UTF-8：按全角算，跳 4 字节 */
            text += 4;
        }
    }

    return width;
}

/* 看板页的 5 行数据格式化到 lcd_label[1..5]。
 * 现在还是占位数据，接真实传感器时只改这一个函数即可。
 * 用 %3d 固定宽度，是为了数字变短时不会留下旧字符。 */

 char node2_weather[2][8]={"Sun","Rain"};
char node2_weather_two[2][8]={"晴","雨"};
char node_mode[2][8]={"Auto","Manual"}; //此参数node1 - node2都有 [自动为0 - 手动为1]
char node2_temp_level[5][10]={"Normal","High_lev1","High_lev2","High_lev3","Abnormal"};

static void Format_Dashboard_Data(void)
{
    if (UI_Content.cur_menu == node1_detail) {
        snprintf(lcd_label[1], sizeof(lcd_label[1]), "Node1:正常");
        snprintf(lcd_label[2], sizeof(lcd_label[2]), "tem:%3dc hem:%3d%%", 27, 61);
        snprintf(lcd_label[3], sizeof(lcd_label[3]), "LUX: 150 lx");
        snprintf(lcd_label[4], sizeof(lcd_label[4]), "状态: nobody");
        snprintf(lcd_label[5], sizeof(lcd_label[5]), "CAN:正常");
    } else if (UI_Content.cur_menu == node2_detail) {
        snprintf(lcd_label[1], sizeof(lcd_label[1]), "Temp_Lev:%-9s",node2_temp_level[node2_state.temp_level]);
        snprintf(lcd_label[2], sizeof(lcd_label[2]), "温度:%2d.%1dc ",node2_state.current_temp/10,node2_state.current_temp%10);
        snprintf(lcd_label[3], sizeof(lcd_label[3]), "风扇:%3d%%", node2_state.fan_pwm_precent);
        snprintf(lcd_label[5], sizeof(lcd_label[5]), "天气: %s",node2_weather[node2_state.rain_state]);
        snprintf(lcd_label[4], sizeof(lcd_label[4]), "百页窗:%3d%%",node2_state.louver_current_percent);
    } 
    else 
    {
        /* sys_main（以及以后可能新增的看板页） */
        snprintf(lcd_label[1], sizeof(lcd_label[1]), "Node1_Mode:Auto");
        snprintf(lcd_label[2], sizeof(lcd_label[2]), "Tem:%3dc Hem:%3d%%", 27, 61);
        snprintf(lcd_label[3], sizeof(lcd_label[3]), "Node2_Mode:%s",node_mode[node2_state.work_mode]);
        snprintf(lcd_label[4], sizeof(lcd_label[4]), "Tem:%2d.%1dc ",node2_state.current_temp/10,node2_state.current_temp%10);
        snprintf(lcd_label[5], sizeof(lcd_label[5]), "Weather:%-4s",node2_weather[node2_state.rain_state]);   //原本为CAN正常
    }
}

/* 判断当前页是不是"看板形态"：中间看数据，底部是菜单按钮。
 * 看板页：sys_main / node1_detail / node2_detail
 * 列表页：node_sub / log_sub / node1_param / node2_param / 两个 control 页
 */
static uint8_t Is_Dashboard_Page(const menu_item_t *menu)
{
    if (menu == sys_main || menu == node1_detail || menu == node2_detail) {
        return 1U;
    }
    return 0U;
}

/* 滑动窗口：保证光标始终落在 [win_top, win_top + 5) 里面。
 * 只在"项数 > 5"时才有意义；否则窗口固定从 0 开始。
 * 必须在 cursor 更新之后调用。 */
static void Update_Window_Offset(void)
{
    if (UI_Content.item_count <= UI_MIDDLE_ROW_COUNT) {
        UI_Content.win_top = 0;
        return;
    }

    if (UI_Content.cursor < UI_Content.win_top) {
        UI_Content.win_top = UI_Content.cursor;                 /* 光标往上越界 */
    } else if (UI_Content.cursor >= UI_Content.win_top + UI_MIDDLE_ROW_COUNT) {
        UI_Content.win_top = UI_Content.cursor - UI_MIDDLE_ROW_COUNT + 1; /* 光标往下越界 */
    }
}

/* =============================================================================
 * 8. 绘制：顶栏
 * ========================================================================== */

/* 标题：只有标题变了才重画（每 500ms 都重画会闪）。
 * 标题区固定 0~87，所以要先清掉旧标题，避免"长标题 -> 短标题"留残影。 */
static void Top_Draw_Title(lcdxx_dev *dev, const char *title)
{
    if (title == s_last_title) {
        return;
    }
    s_last_title = title;

    lcdxx_dma_sync_area_fill(dev, UI_AREA_X0, UI_TOP_Y0, UI_TITLE_AREA_X1, UI_TOP_Y1, WHITE);
    lcdxx_show_text(dev, UI_TITLE_X, 4, title, BLACK, WHITE);
}

/* 时钟：固定 8 个字符，位置固定在 x=88，所以不需要清背景也不会留残影 */
static void Top_Draw_Clock(lcdxx_dev *dev)
{
    char text[12];//原本为9

    snprintf(text, sizeof(text), "%02d:%02d:%02d",
             ds1302_one.time_data.hour,
             ds1302_one.time_data.min,
             ds1302_one.time_data.sec);

    lcdxx_show_text(dev, UI_TIME_X, 4, text, BLACK, WHITE);
}

/* 故障横幅：同一等级只画一次，避免每 500ms 闪一下 */
static void Top_Draw_Fault(lcdxx_dev *dev)
{
    const uint8_t *icon;    //图标
    const char    *message; //信息
    uint16_t       color;

    if (s_fault_drawn == s_fault_level ) {
        return;
    }
    s_fault_drawn = s_fault_level;  //避免下次重复绘画

    icon    = (s_fault_level >= temp_abnormal) ? ICON_BOLT : ICON_BELL;
    message = (s_fault_level >= temp_abnormal) ? "CAN紧急!" : "CAN异常!";
    color   = (s_fault_level >= temp_abnormal) ? RED : ORANGE;

    lcdxx_dma_sync_area_fill(dev, UI_AREA_X0, UI_TOP_Y0, UI_AREA_X1, UI_TOP_Y1, WHITE);
    lcdxx_show_icon(dev, 6, 3, icon, color, WHITE);
    lcdxx_show_text(dev, 26, 4, message, color, WHITE);
}

/* 顶栏总入口：故障横幅优先，否则显示"标题 + 时钟" */
static void Top_Update(lcdxx_dev *dev)
{
    if (s_fault_tick > 0U && s_fault_level >= temp_high_lev3)   //只画三级-及以上
    {
        Top_Draw_Fault(dev);
        return;
    }

    /* 如果上一帧画的是故障横幅（收到"清除"通知，但倒计时还没走完），
     * 先把顶栏清一次，否则残留的铃铛/文字不会被标题盖住。 */
    if (s_fault_drawn != 0U) {
        Clear_top(dev, WHITE);
    }

    Top_Draw_Title(dev, Get_Current_Page_Title(UI_Content.cur_menu));
    Top_Draw_Clock(dev);
}

/* =============================================================================
 * 9. 绘制：中部
 * ========================================================================== */

/* 画一行"参数项"：左边标题（可带图标），右边数值/状态。
 *
 * 颜色约定：
 *   选中行   ：黑底白字
 *   锁定行   ：灰色（图标、标题、数值都变灰）
 *   手动未确认：模式值用橙色 + 星号
 *   编辑中   ：数值用黑底白字高亮
 */
static void Draw_List_Param_Row(lcdxx_dev *dev, const menu_item_t *item,
                                uint8_t actual_idx, uint16_t y)
{
    uint8_t  selected  = (actual_idx == (uint8_t)UI_Content.cursor) ? 1U : 0U;
    uint8_t  editing   = (selected && UI_Content.is_editing == 1U) ? 1U : 0U;
    uint8_t  locked;
    uint8_t  unconfirmed;
    int16_t  value;
    uint16_t text_x = UI_LIST_TEXT_X;
    uint16_t title_color;
    uint16_t title_bg;
    uint16_t value_color;
    char     text[16];

    /* 防御：声明了 Item_Param_int 却忘填 param_ptr，会在这里空指针跑飞。
     * 调用方已经判断过 param_ptr != NULL，这里再判一次，多一层保险。 */
    if (item->param_ptr == NULL) {
        return;
    }

    value       = *(item->param_ptr);
    locked      = Is_Param_Locked(item);
    unconfirmed = Is_Mode_Unconfirmed(item);

    /* 图标：只有"图标 + 2px 间隔 + 标题"不会碰到右侧数值时才画 */
    if (item->icon != NULL &&
        (UI_LIST_ICON_X + 16U + 2U + Utf8_Width(item->title)) <= (UI_VALUE_X - 4U)) {
        lcdxx_show_icon(dev, UI_LIST_ICON_X, y, item->icon,
                        selected ? WHITE : (locked ? GRAY : BLUE),
                        selected ? BLACK : WHITE);
        text_x = UI_LIST_TEXT_WITH_ICON_X;
    }

    /* 右侧要显示的文字：锁定 / 自动 / 手动 / 括号数值 */
    if (locked && item->is_mode_switch) {
        /* 下发中会把模式也锁住，但仍要显示当前模式值，否则用户以为值丢了 */
        snprintf(text, sizeof(text), "%s",
                 (value == item->min_val) ? "自动" : "手动");
    } else if (locked) {
        snprintf(text, sizeof(text), "锁定");
    } else if (item->style == PARAM_STYLE_TOGGLE) {
        if (unconfirmed) {
            snprintf(text, sizeof(text), "手动*");   /* 手动但还没被 ACK */
        } else {
            snprintf(text, sizeof(text), "%s",
                     (value == item->min_val) ? "自动" : "手动");
        }
    } else if (editing) {
        snprintf(text, sizeof(text), "<%d>", value);
    } else {
        snprintf(text, sizeof(text), "[%d]", value);
    }

    /* 取色 */
    title_color = selected ? WHITE : (locked ? GRAY : BLACK);
    title_bg    = selected ? BLACK : WHITE;
    value_color = locked ? GRAY : (unconfirmed ? ORANGE : BLACK);

    if (editing) {
        /* 调参中：标题保持白底黑字，数值区反色高亮（和点击前一样的观感） */
        lcdxx_show_text(dev, text_x, y, item->title, BLACK, WHITE);
        lcdxx_show_text(dev, UI_VALUE_X, y, text, WHITE, BLACK);
    } else {
        lcdxx_show_text(dev, text_x, y, item->title, title_color, title_bg);
        lcdxx_show_text(dev, UI_VALUE_X, y, text, value_color, WHITE);
    }
}

/* 画一行"普通项"（子菜单 / 动作项）：只有标题，没有右侧数值 */
static void Draw_List_Plain_Row(lcdxx_dev *dev, const menu_item_t *item,
                                uint8_t actual_idx, uint16_t y)
{
    uint8_t  selected = (actual_idx == (uint8_t)UI_Content.cursor) ? 1U : 0U;
    uint16_t text_x   = UI_LIST_TEXT_X;

    /* 图标 + 标题 不超过整行宽度时才画（右边留 3px 给边框） */
    if (item->icon != NULL &&
        (UI_LIST_ICON_X + 16U + 2U + Utf8_Width(item->title)) <= (UI_AREA_X1 - 6U)) {
        lcdxx_show_icon(dev, UI_LIST_ICON_X, y, item->icon,
                        selected ? WHITE : BLUE,
                        selected ? BLACK : WHITE);
        text_x = UI_LIST_TEXT_WITH_ICON_X;
    }

    lcdxx_show_text(dev, text_x, y, item->title,
                    selected ? WHITE : BLACK,
                    selected ? BLACK : WHITE);
}

/* 中部总入口：看板页刷 5 行数据，列表页刷菜单行 */
static void Middle_Update(lcdxx_dev *dev)
{
    if (Is_Dashboard_Page(UI_Content.cur_menu)) {
        /* ---- 看板：5 行监控数据 ---- */
        Format_Dashboard_Data();

        for (uint8_t i = 1U; i <= 5U; i++) {
            uint16_t y = (uint16_t)(UI_ROW_Y0 + (i - 1U) * UI_ROW_HEIGHT);

            /* 先刷白一行，再写字：防止新旧文字长度不同留下残影 */
            lcdxx_dma_sync_area_fill(dev, 4, y, 155, (uint16_t)(y + 15U), WHITE);
            lcdxx_show_text(dev, 6, y, lcd_label[i], BLACK, WHITE);
        }
        return;
    }

    /* ---- 列表：只画窗口内的行 ---- */
    {
        uint8_t valid_rows = (UI_Content.item_count < UI_MIDDLE_ROW_COUNT)
                             ? UI_Content.item_count
                             : UI_MIDDLE_ROW_COUNT;

        for (uint8_t row = 0U; row < valid_rows; row++) {
            uint8_t actual_idx = (uint8_t)(UI_Content.win_top + row);
            uint16_t y = (uint16_t)(UI_ROW_Y0 + row * UI_ROW_HEIGHT);
            const menu_item_t *item = &UI_Content.cur_menu[actual_idx];

            /* 整行先刷白，彻底清掉上一帧的残留 */
            lcdxx_dma_sync_area_fill(dev, 4, y, 155, (uint16_t)(y + 15U), WHITE);

            if (item->type == Item_Param_int && item->param_ptr != NULL) {
                Draw_List_Param_Row(dev, item, actual_idx, y);
            } else {
                Draw_List_Plain_Row(dev, item, actual_idx, y);
            }
        }
    }
}

/* =============================================================================
 * 10. 绘制：底栏
 * ========================================================================== */

/* 下发结果的横幅：下发中 / 成功 / 失败，优先级最高，会盖住底栏其它内容 */
static void Draw_Send_Banner(lcdxx_dev *dev)
{
    const uint8_t *icon    = ICON_HOURGLASS;
    const char    *message = "Sending...";
    uint16_t       color   = BLUE;

    if (s_send_state == SEND_ST_OK) {
        icon    = ICON_CHECK;
        message = "Send-Success";
        color   = GREEN;
    }
    else if(s_send_state == SEND_ST_ERR_EEPROM)
    {
        icon    = ICON_CROSS;       //符号
        message = "Save-Error";
        color   = YELLOW;
    }
    else if(s_send_state == SEND_ST_ERR_RAIN)
    {
        icon    = ICON_CROSS;       //符号
        message = "Node2-Raining";
        color   = YELLOW;
    }
    else if (s_send_state == SEND_ST_FAIL) 
    {
        icon    = ICON_CROSS;
        message = "Send-Error";
        color   = RED;
    }

    lcdxx_dma_sync_area_fill(dev, UI_AREA_X0, UI_BOTTOM_Y0, UI_AREA_X1, UI_BOTTOM_Y1, WHITE);
    lcdxx_show_icon(dev, 6, 108, icon, color, WHITE);
    lcdxx_show_text(dev, 28, 108, message, color, WHITE);
}

/* 看板页底部的横向 Tab（最多 3 个） */
static void Draw_Dashboard_Tabs(lcdxx_dev *dev)
{
    static const uint16_t tab_x[UI_TAB_COUNT_MAX] = { UI_TAB_X0, UI_TAB_X1, UI_TAB_X2 };
    uint8_t tab_count = (UI_Content.item_count <= UI_TAB_COUNT_MAX)
                        ? UI_Content.item_count
                        : UI_TAB_COUNT_MAX;

    for (uint8_t i = 0U; i < tab_count; i++) {
        const char *text = UI_Content.cur_menu[i].title;

        if (i == (uint8_t)UI_Content.cursor) {
            lcdxx_show_text(dev, tab_x[i], 108, text, WHITE, BLACK);
        } else {
            lcdxx_show_text(dev, tab_x[i], 108, text, BLACK, WHITE);
        }
    }
}

/* 列表页底部右侧的页码 "[x/x]"，按实际字符数右对齐。
 * 右边缘固定在 156，不会越界，也不会因为位数变化留残影。 */
static void Draw_Page_Indicator(lcdxx_dev *dev)
{
    char    text[16];
    int     length;
    uint16_t x;

    length = snprintf(text, sizeof(text), "[%d/%d]",
                      (int)UI_Content.cursor + 1, (int)UI_Content.item_count);
    if (length < 0) {
        return;
    }

    x = (uint16_t)(UI_AREA_X1 - (uint16_t)length * 8U);
    lcdxx_show_text(dev, x, 108, text, BLACK, WHITE);
}

/* ---- 参数编辑器：三种风格 ---- */

/* 风格 A：乒乓开关（自动 / 手动） */
static void Draw_Editor_Toggle(lcdxx_dev *dev, const menu_item_t *item,
                               int16_t value, int16_t min)
{
    uint16_t w      = 52U;
    uint16_t y      = 108U;
    uint16_t x1     = 8U;
    uint16_t x2;
    uint8_t  auto_on = (value == min) ? 1U : 0U;

    if (item->icon != NULL) {
        x1 = 26U;
    }
    x2 = (uint16_t)(x1 + w + 4U);

    lcdxx_dma_sync_area_fill(dev, x1, y, (uint16_t)(x1 + 2U * w + 4U), (uint16_t)(y + 15U), WHITE);

    if (auto_on) {
        lcdxx_dma_sync_area_fill(dev, x1, y, (uint16_t)(x1 + w), (uint16_t)(y + 15U), BLACK);
    } else {
        lcdxx_dma_sync_area_fill(dev, x2, y, (uint16_t)(x2 + w), (uint16_t)(y + 15U), BLACK);
    }

    lcdxx_show_text(dev, (uint16_t)(x1 + (w - 32U) / 2U), y, "自动",
                    auto_on ? WHITE : BLACK, auto_on ? BLACK : WHITE);
    lcdxx_show_text(dev, (uint16_t)(x2 + (w - 32U) / 2U), y, "手动",
                    auto_on ? BLACK : WHITE, auto_on ? WHITE : BLACK);
}

/* 风格 B：百叶窗开度（4 片叶片，按百分比点亮） */
static void Draw_Editor_Blinds(lcdxx_dev *dev, const menu_item_t *item,
                               int16_t value, uint16_t percent)
{
    uint16_t x0 = 8U;
    uint16_t x1 = 96U;
    uint16_t y0 = 109U;
    uint16_t y1 = 122U;
    uint8_t  blade_count = 4U;
    char     text[8];

    if (item->icon != NULL) {
        x0 = 26U;
    }

    lcdxx_dma_sync_area_fill(dev, x0, y0, x1, y1, WHITE);
    lcdxx_draw_line(dev, x0, x0, y0, y1, BLUE);     /* 左导轨 */
    lcdxx_draw_line(dev, x1, x1, y0, y1, BLUE);     /* 右导轨 */

    if (blade_count < 2U) {
        return;                                     /* 至少 2 片，否则下面的除法没有意义 */
    }

    for (uint8_t i = 0U; i < blade_count; i++) {
        uint16_t y;
        uint16_t color;

        y = (uint16_t)(y1 - 1U - (uint16_t)i * ((y1 - y0 - 1U) / (blade_count - 1U)));
        color = ((((uint32_t)(i + 1U) * 100U) / blade_count) <= percent) ? BLUE : GRAY;

        lcdxx_draw_line(dev, x0, x1, y, y, color);
    }

    snprintf(text, sizeof(text), "%-3d", (int)value);
    lcdxx_show_text(dev, 102, 108, text, BLACK, WHITE);
}

/* 风格 C：通用条形 + 数值(带单位) */
static void Draw_Editor_Bar(lcdxx_dev *dev, const menu_item_t *item,
                            int16_t value, const char *unit, uint16_t percent)
{
    uint16_t x0 = 8U;
    uint16_t x1 = 96U;
    uint16_t y0 = 110U;
    uint16_t y1 = 121U;
    uint16_t max_fill_width;
    uint16_t fill_width;
    char     text[12];

    if (item->icon != NULL) {
        x0 = 26U;
    }

    max_fill_width = (uint16_t)((x1 - 2U) - (x0 + 2U));
    fill_width     = (uint16_t)(((uint32_t)max_fill_width * percent) / 100U);

    /* 外框 */
    lcdxx_draw_line(dev, x0, x1, y0, y0, BLUE);
    lcdxx_draw_line(dev, x0, x1, y1, y1, BLUE);
    lcdxx_draw_line(dev, x0, x0, y0, y1, BLUE);
    lcdxx_draw_line(dev, x1, x1, y0, y1, BLUE);

    /* 填充：先画蓝条，再把右边没用到的部分刷白 */
    if (fill_width > 0U) {
        lcdxx_dma_sync_area_fill(dev, (uint16_t)(x0 + 2U), (uint16_t)(y0 + 2U),
                                 (uint16_t)(x0 + 2U + fill_width), (uint16_t)(y1 - 2U), BLUE);
    }
    if (fill_width < max_fill_width) {
        lcdxx_dma_sync_area_fill(dev, (uint16_t)(x0 + 2U + fill_width), (uint16_t)(y0 + 2U),
                                 (uint16_t)(x1 - 2U), (uint16_t)(y1 - 2U), WHITE);
    }

    /* 数值区先刷白，再画固定宽度的文字。
     * "%3d%-3s" 总共 6 个字符 = 48px，从 102 到 150，不会碰到边框，
     * 也不会因为 "100%" -> "0%" 变短而留下旧字符。 */
    lcdxx_dma_sync_area_fill(dev, 100, 108, 156, 123, WHITE);
    snprintf(text, sizeof(text), "%3d%-3s", (int)value, unit);
    lcdxx_show_text(dev, 102, 108, text, BLACK, WHITE);
}

/* 参数编辑器总入口：按 style 选择一种画法 */
static void Draw_Param_Editor(lcdxx_dev *dev, const menu_item_t *item)
{
    int16_t     value = 0;
    int16_t     min   = item->min_val;
    int16_t     max   = item->max_val;
    const char *unit  = (item->unit != NULL) ? item->unit : "";
    uint16_t    percent = 0U;

    if (item->param_ptr == NULL) {
        return;                         /* 理论不会发生，防御性返回 */
    }

    value = *(item->param_ptr);

    /* 图标画在左下角；有图标时条形/叶片整体右移 */
    if (item->icon != NULL) {
        lcdxx_show_icon(dev, 6, 108, item->icon, BLUE, WHITE);
    }

    /* 百分比：0~100。max==min 时避免除零。 */
    if (max > min) {
        percent = (uint16_t)(((int32_t)(value - min) * 100) / (max - min));
    }

    switch (item->style) {
        case PARAM_STYLE_TOGGLE:
            Draw_Editor_Toggle(dev, item, value, min);
            break;
        case PARAM_STYLE_BLINDS:
            Draw_Editor_Blinds(dev, item, value, percent);
            break;
        case PARAM_STYLE_BAR:
        default:
            Draw_Editor_Bar(dev, item, value, unit, percent);
            break;
    }
}

/* 底栏总入口。优先级从高到低：
 *   1) 下发横幅
 *   2) 看板页的横向 Tab
 *   3) 调参态的编辑器
 *   4) 列表页的"锁定提示"或页码
 */
static void Bottom_Update(lcdxx_dev *dev)
{
    const menu_item_t *item;

    if (UI_Content.item_count == 0U) {
        Clear_bottom(dev, WHITE);
        return;
    }

    /* 1) 下发结果横幅 */
    if (s_send_tick > 0U) 
    {
        Draw_Send_Banner(dev);
        return;
    }

    /* 2) 看板页：横向 Tab */
    if (Is_Dashboard_Page(UI_Content.cur_menu)) {
        Draw_Dashboard_Tabs(dev);
        return;
    }

    item = &UI_Content.cur_menu[UI_Content.cursor];

    /* 3) 调参态：参数编辑器 */
    if (UI_Content.is_editing == 1U &&
        item->type == Item_Param_int &&
        item->param_ptr != NULL) {
        Draw_Param_Editor(dev, item);
        return;
    }

    /* 4) 光标停在被锁定的参数上：底部直接说明原因，比页码有用 */
    if (Is_Param_Locked(item)) {
        lcdxx_dma_sync_area_fill(dev, UI_AREA_X0, UI_BOTTOM_Y0, UI_AREA_X1, UI_BOTTOM_Y1, WHITE);

        if (Send_Is_Busy()) {
            lcdxx_show_text(dev, 6, 108, "下发中,请稍候", BLUE, WHITE);
        } else {
            lcdxx_show_text(dev, 6, 108, "锁定:先切手动下发", ORANGE, WHITE);
        }
        return;
    }

    /* 5) 普通列表页：页码 */
    lcdxx_dma_sync_area_fill(dev, UI_AREA_X0, UI_BOTTOM_Y0, UI_AREA_X1, UI_BOTTOM_Y1, WHITE);
    Draw_Page_Indicator(dev);
}

/* 整页重画：只在"切页"这种大动作时用。
 * 局部刷新（旋转、调参）不要走这里，否则会闪。 */
static void Redraw_Page(lcdxx_dev *dev)
{
    Clear_top(dev, WHITE);
    Top_Update(dev);

    Clear_middle(dev, WHITE);
    Middle_Update(dev);

    Clear_bottom(dev, WHITE);
    Bottom_Update(dev);
}

/* =============================================================================
 * 11. 事件处理
 * ========================================================================== */

/* 旋转：
 *   - 调参态：改值，不移动光标
 *   - 导航态：移动光标，循环
 * 看板页只重画底栏（中间是数据，不随光标变）；
 * 列表页要重画中间（高亮移动）+ 底栏（页码）。
 */
static void EC11_On_Rotate(lcdxx_dev *dev, int8_t dir)
{
    const menu_item_t *item;

    if (UI_Content.item_count == 0U) {
        return;                         /* 空菜单：没有可以移动的项 */
    }
    if ((uint8_t)UI_Content.cursor >= UI_Content.item_count) {
        UI_Content.cursor = 0;          /* 防御：光标越界时拉回 0 */
    }

    item = &UI_Content.cur_menu[UI_Content.cursor];

    /* ---- 情况 1：正在调参 ---- */
    if (item->type == Item_Param_int && UI_Content.is_editing == 1U) {
        int16_t next_value;

        /* 兜底：如果刚被锁上（例如 ACK 超时判失败），旋转不改值，直接退出编辑 */
        if (Is_Param_Locked(item)) {
            UI_Content.is_editing = 0U;
            Clear_bottom(dev, WHITE);
            Middle_Update(dev);
            Bottom_Update(dev);
            return;
        }

        if (item->param_ptr == NULL) {
            UI_Content.is_editing = 0U;
            return;
        }

        if (item->style == PARAM_STYLE_TOGGLE) {
            /* 模式开关：在最小值/最大值之间来回切，不受 step 影响 */
            next_value = (*(item->param_ptr) == item->min_val)
                         ? item->max_val
                         : item->min_val;
        } else {
            next_value = (int16_t)(*(item->param_ptr) + (item->step * dir));

            /* 上下限保护 */
            if (next_value > item->max_val) next_value = item->max_val;
            if (next_value < item->min_val) next_value = item->min_val;
        }

        *(item->param_ptr) = next_value;

        /* 数字在中间、进度条在底部，两块都要刷新 */
        Middle_Update(dev);
        Bottom_Update(dev);
        return;
    }

    /* ---- 情况 2：导航态，移动光标 ---- */
    UI_Content.cursor = (int8_t)((UI_Content.cursor + dir + UI_Content.item_count)
                                  % UI_Content.item_count);
    Update_Window_Offset();             /* 必须放在 cursor 更新之后 */

    if (Is_Dashboard_Page(UI_Content.cur_menu)) {
        Bottom_Update(dev);             /* 看板：中间数据不动，只切 Tab 高亮 */
    } else {
        Middle_Update(dev);             /* 列表：高亮移动 */
        Bottom_Update(dev);             /* 页码跟着变 */
    }
}

/* 单击：
 *   - 子菜单项：入栈，进入下一层
 *   - 动作项  ：执行 action
 *   - 参数项  ：进入/退出调参态
 */
static void EC11_On_Click(lcdxx_dev *dev)
{
    const menu_item_t *selected;

    if (UI_Content.item_count == 0U) {
        return;
    }

    selected = &UI_Content.cur_menu[UI_Content.cursor];

    /* ---- 子菜单 ---- */
    if (selected->type == Item_SubMenu) {
        if (selected->children == NULL || selected->child_count == 0U) {
            return;                     /* 防御：空子菜单按下去什么也不做，避免 item_count=0 */
        }
        if (UI_Content.cur_stack_depth >= UI_STACK_MAX_DEPTH) {
            return;                     /* 栈满：不再往下进 */
        }

        /* 1) 记录当前现场 */
        UI_Content.stack[UI_Content.cur_stack_depth].menu       = UI_Content.cur_menu;
        UI_Content.stack[UI_Content.cur_stack_depth].cursor     = UI_Content.cursor;
        UI_Content.stack[UI_Content.cur_stack_depth].item_count = UI_Content.item_count;
        UI_Content.stack[UI_Content.cur_stack_depth].win_top    = UI_Content.win_top;
        UI_Content.cur_stack_depth++;

        /* 2) 切换到子菜单 */
        UI_Content.cur_menu   = selected->children;
        UI_Content.item_count = selected->child_count;
        UI_Content.cursor     = 0;
        UI_Content.win_top    = 0;
        UI_Content.is_editing = 0;

        /* 3) 整页重画（标题也变了） */
        Redraw_Page(dev);
        return;
    }

    /* ---- 动作项 ---- */
    if (selected->type == Item_Action) {
        if (selected->action == NULL) {
            return;                     /* 例如"系统状态"：只用于停留，不执行动作 */
        }

        selected->action();

        /* 下发动作会改变锁状态/横幅，需要马上重画相关区域 */
        if (Is_Control_Page(UI_Content.cur_menu)) {
            Middle_Update(dev);
        }
        Bottom_Update(dev);
        return;
    }

    /* ---- 参数项 ---- */
    if (selected->type == Item_Param_int) {
        if (Is_Param_Locked(selected)) {
            UI_Content.is_editing = 0U;
            Clear_bottom(dev, WHITE);
            Middle_Update(dev);
            Bottom_Update(dev);         /* 底部会显示"锁定:先切手动下发" */
            return;
        }

        UI_Content.is_editing = (UI_Content.is_editing == 1U) ? 0U : 1U;

        Clear_bottom(dev, WHITE);
        Middle_Update(dev);
        Bottom_Update(dev);
    }
}

/* 长按：
 *   - 调参态：先退出调参
 *   - 否则  ：出栈，回到上一层，并恢复当时的光标和窗口位置
 */
static void EC11_On_Long_Press(lcdxx_dev *dev)
{
    if (UI_Content.is_editing == 1U) {
        UI_Content.is_editing = 0U;
        Clear_bottom(dev, WHITE);
        Middle_Update(dev);
        Bottom_Update(dev);
        return;
    }

    if (UI_Content.cur_stack_depth == 0U) {
        return;                         /* 已经在主菜单，没有上一级 */
    }

    UI_Content.cur_stack_depth--;

    UI_Content.cur_menu   = UI_Content.stack[UI_Content.cur_stack_depth].menu;
    UI_Content.item_count = UI_Content.stack[UI_Content.cur_stack_depth].item_count;
    UI_Content.win_top    = UI_Content.stack[UI_Content.cur_stack_depth].win_top;
    UI_Content.cursor     = UI_Content.stack[UI_Content.cur_stack_depth].cursor;
    UI_Content.is_editing = 0;

    Redraw_Page(dev);
}

/* 双击：无论在哪一层，直接回主菜单。
 * 注意：必须把返回栈清空，否则之后长按会"退"到一个已经不存在的旧页面。 */
static void EC11_On_Double_Press(lcdxx_dev *dev)
{
    if (UI_Content.cur_menu == sys_main) {
        return;
    }

    UI_Content.cur_menu        = sys_main;
    UI_Content.item_count      = MENU_COUNT_SYS_MAIN;
    UI_Content.cursor          = 0;
    UI_Content.win_top         = 0;
    UI_Content.is_editing      = 0;
    UI_Content.cur_stack_depth = 0;

    Redraw_Page(dev);
}

/* 事件分发：应用层只调用这一个入口 */
void UI_HandleEc11Event(lcdxx_dev *dev, uint8_t event)
{
    switch (event) {
        case cw:
            EC11_On_Rotate(dev, 1);
            break;

        case ccw:
            EC11_On_Rotate(dev, -1);
            break;

        case single_click:
            EC11_On_Click(dev);
            break;

        case double_click:
            EC11_On_Double_Press(dev);
            break;

        case long_press:
            EC11_On_Long_Press(dev);
            break;

        default:
            break;
    }
}

/* =============================================================================
 * 12. 初始化与周期刷新
 * ========================================================================== */

/**
 * @brief 菜单初始化：复位所有状态，清屏，画第一帧
 * @param dev 屏幕设备对象
 *
 * 注意这里用 memset 把 UI_Content 整个清零，包括返回栈；
 * 然后再设置主菜单。这样即使重复调用 UI_Init，也不会残留旧页面。
 */
void UI_Init(lcdxx_dev *dev)
{
    /* 1) 复位运行时状态 */
    memset(&UI_Content, 0, sizeof(UI_Content));
    UI_Content.cur_menu        = sys_main;
    UI_Content.item_count      = MENU_COUNT_SYS_MAIN;
    UI_Content.win_top         = 0;
    UI_Content.cursor          = 0;
    UI_Content.is_editing      = 0;
    UI_Content.cur_stack_depth = 0;

    /* 2) 复位下发/故障状态 */
    s_send_state      = SEND_ST_IDLE;
    s_send_tick       = 0U;
    s_pending_cmd     = CMD_NONE;
    s_node1_manual_ok = 0U;
    s_node2_manual_ok = 0U;
    s_lock_dirty      = 0U;
    s_fault_level     = 0U;
    s_fault_tick      = 0U;
    s_last_title      = NULL;
    s_fault_drawn     = 0U;

    /* 3) 清屏 + 边框 */
    Clear_top(dev, WHITE);
    Clear_middle(dev, WHITE);
    Clear_bottom(dev, WHITE);
    border_refresh(dev);

    /* 4) 画第一帧 */
    Top_Update(dev);
    Middle_Update(dev);
    Bottom_Update(dev);
}

/**
 * @brief 500ms 周期刷新
 * @param dev 屏幕设备对象
 *
 * 做四件事：
 *   1) 故障横幅倒计时；
 *   2) 下发横幅倒计时（SENDING 超时 -> 自动判失败）；
 *   3) 顶栏时钟 / 看板数据；
 *   4) 如果 CAN 中断刚改变了解锁状态，补一次重画。
 */
void UI_Periodic_Update(lcdxx_dev *dev)
{
    /* ---- 1) 故障横幅倒计时 ---- */
    if (s_fault_tick > 0U) {
        s_fault_tick--;

        if (s_fault_tick == 0U) {
            s_fault_level = 0U;
            Clear_top(dev, WHITE);      /* 清掉横幅，下面 Top_Update 会画回时钟 */
        }
    }

    /* ---- 2) 下发横幅倒计时 ---- */
    if (s_send_tick > 0U) {
        s_send_tick--;

        if (s_send_tick == 0U) {
            if (s_send_state == SEND_ST_SENDING) {
                /* 5 秒还没等到 ACK：判失败，并把解锁状态锁回去 */
                s_send_state = SEND_ST_FAIL;
                s_send_tick  = UI_SEND_RESULT_TICKS;
                Apply_Send_Result(SEND_ST_FAIL);
            } else {
                /* 成功/失败提示结束：清掉横幅，恢复正常底栏 */
                Clear_bottom(dev, WHITE);
            }
        }

        Bottom_Update(dev);
    }

    /* ---- 3) 顶栏：时钟 / 故障横幅 ---- */
    Top_Update(dev);

    /* ---- 4) 看板页刷新中间 5 行数据 ----
     * 这里只覆盖文字、不清屏，避免 2Hz 闪烁。
     * 前提是 Format_Dashboard_Data 里用了固定宽度（%3d）。 */
    if (Is_Dashboard_Page(UI_Content.cur_menu)) {
        Format_Dashboard_Data();

        for (uint8_t i = 1U; i <= 5U; i++) {
            uint16_t y = (uint16_t)(UI_ROW_Y0 + (i - 1U) * UI_ROW_HEIGHT);

            lcdxx_show_text(dev, 6, y, lcd_label[i], BLACK, WHITE);
        }
    }

    /* ---- 5) 解锁状态刚变化：补一次重画 ----
     * 绝不能在 CAN 中断里刷屏，所以中断只置 s_lock_dirty。 */
    if (s_lock_dirty != 0U) {
        s_lock_dirty = 0U;

        if (Is_Control_Page(UI_Content.cur_menu) && UI_Content.item_count > 0U) {
            const menu_item_t *item = &UI_Content.cur_menu[UI_Content.cursor];

            /* 刚被锁上时，如果还停在调参态，强制退出，避免"能转但没反应" */
            if (Is_Param_Locked(item)) {
                UI_Content.is_editing = 0U;
            }

            Middle_Update(dev);
            Clear_bottom(dev, WHITE);
            Bottom_Update(dev);
        }
    }
}

/* =============================================================================
 * 13. 边框
 * ========================================================================== */

/**
 * @brief 画外边框和两条区域分割线
 * @param dev 屏幕设备对象
 *
 * 外框向内收缩 2px，保证肉眼能看全；
 * 分割线在 Y=21 和 Y=106，正好落在三个区域之间。
 */
void border_refresh(lcdxx_dev *dev)
{
    /* 外框：上下横线 */
    lcdxx_draw_line(dev, 2, 157, 2, 2, BLUE);
    lcdxx_draw_line(dev, 2, 157, 125, 125, BLUE);
    /* 外框：左右竖线 */
    lcdxx_draw_line(dev, 2, 2, 2, 125, BLUE);
    lcdxx_draw_line(dev, 157, 157, 2, 125, BLUE);
    /* 区域分割线 */
    lcdxx_draw_line(dev, 3, 156, 21, 21, BLUE);
    lcdxx_draw_line(dev, 3, 156, 106, 106, BLUE);
}
