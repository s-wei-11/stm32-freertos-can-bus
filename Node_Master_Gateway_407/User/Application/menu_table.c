/**
 * @file menu_table.c
 * @brief 菜单数据表：整棵菜单树（一级/二级/三级/四级）的只读定义
 *
 * =============================================================================
 * 这个文件只放"数据"，不放逻辑：
 *   sys_main      一级：系统状态 / 节点 / 日志
 *   node_sub      二级：节点1/节点2 详情、参数、控制
 *   log_sub       二级：异常日志
 *   node1_detail  三级：节点1 看板
 *   node2_detail  三级：节点2 看板
 *   node1_param   三级：节点1 参数列表（8 项）
 *   node2_param   三级：节点2 参数列表（7 项）
 *   node1_control 四级：节点1 人工控制
 *   node2_control 四级：节点2 人工控制
 *
 * 改菜单只改这里：加一项 / 改标题 / 改上下限 / 换图标。
 * 数组长度由 menu.h 里的 MENU_COUNT_xxx 宏约束，文件末尾有 _Static_assert。
 * 动作函数（Action_Send_NodeXxx）定义在 menu_core.c，声明在 menu.h。
 *
 * 全部是 const，放在 Flash，不占 RAM。
 * =============================================================================
 */
#include "menu.h"
#include "font.h"        /* ICON_xxx 图标字模 */
#include "node_param.h"  /* g_param：参数项指向的字段 */

/* 编译期检查用的小工具 */
#define MENU_ARRAY_SIZE(a)      (sizeof(a) / sizeof((a)[0]))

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
        .max_val     = 500,
        .param_ptr   = &g_param.node1_param[4],
        .icon        = ICON_SUN,
        .unit        = "Lux",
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
