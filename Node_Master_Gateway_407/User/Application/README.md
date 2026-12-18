# 菜单模块重构说明

重构对象：`User\Application\menu.h`、`menu_core.c`
产出位置：`default-workspace\menu_refactor\`
验证：用工程同款 `arm-none-eabi-gcc 14.3.1`，按 `compile_commands.json` 的完整头文件路径，`-Wall -Wextra -std=gnu11 -fsyntax-only` 编译通过（0 error / 0 warning）。

> 日志模块（`log.h` / `log.c`、日志页、SD 写入）的设计说明见 [LOG_SYSTEM.md](LOG_SYSTEM.md)。

> 这次没有直接覆盖你工程里的文件，因为你在我评审之后又改过 `menu_core.c`
> （20:36 那次，加了双击清栈）。所以我把新版放在工作区，方便你先 diff 再替换。
> 替换步骤在最后一节。

---

## 一、我做了哪些事（按重要性排序）

### 1. 结构重排，让文件"能顺着读"

原文件 1512 行，函数、菜单表、注释、旧代码混在一起。新版按固定顺序分成 13 节：

```
文件头（这个模块在干什么 / 建议阅读顺序 / 已知限制）
 1. 常量
 2. 内部状态（哪些变量会被中断改）
 3. 内部函数声明（一眼看到模块全貌）
 4. 下发与门禁
 5. 菜单数据表 + 编译期数量检查
 6. 全局 UI 状态
 7. 绘制基础（清屏、标题、时钟、宽度计算）
 8. 绘制：顶栏
 9. 绘制：中部
10. 绘制：底栏
11. 事件处理
12. 初始化与周期刷新
13. 边框
```

每个函数上面都有固定格式的注释：**作用 / 参数 / 返回 / 注意**。
关键判断（门禁的 6 个条件、窗口滑动、状态机超时）都在行内解释了"为什么"，不是只写"是什么"。

### 2. 删掉了"对话式注释"和死代码

- 删除：`// 原来写法（保留备查）`、整段被注释掉的旧实现、顶部"四步落地法"、底部与代码不一致的架构说明。
- 保留：真正解释设计意图的注释（为什么要历史栈、为什么用 g_param 而不是影子数组、为什么中断里不画屏）。
- 修正：原文档写"长按恢复 sys_main"，实际实现是**出栈**，已改正。
- 结果：总行数 1730 行，其中纯代码约 1265 行、注释 238 行、空行 227 行。
  比原来长，是因为每个函数都补了"作用/参数/注意"，并且一个字段一行；换来的是一眼能看懂。

### 3. 内部函数全部 `static` + 前置声明

- 原来 `Clear_top`、`top_update`、`Is_Dashboard_Page` 等都没有 `static`，也没有在头文件声明，属于"全局符号 + 隐式约定"。
- 现在只有 6 个对外符号：`UI_Init`、`UI_Periodic_Update`、`UI_HandleEc11Event`、`UI_Commit_Send_State`、`UI_Notify_CAN_Fault`、`border_refresh`，与 `menu.h` 完全一致。
- 已确认其他 .c 文件没有引用这些内部函数，不会有链接问题。

### 4. 拆分长函数，降低单函数复杂度

| 原函数 | 拆成 |
|---|---|
| `middle_update`（约 130 行） | `Middle_Update` + `Draw_List_Param_Row` + `Draw_List_Plain_Row` |
| `bottom_update`（约 70 行） | `Bottom_Update` + `Draw_Send_Banner` + `Draw_Dashboard_Tabs` + `Draw_Page_Indicator` + `Draw_Param_Editor` |
| `Draw_Param_Editor`（3 种风格挤在一起） | `Draw_Editor_Toggle` / `Draw_Editor_Blinds` / `Draw_Editor_Bar` |
| `top_update` | `Top_Update` + `Top_Draw_Title` + `Top_Draw_Clock` + `Top_Draw_Fault` |

### 5. 命名统一（只改本模块内部，不动对外接口）

- 函数统一 `大驼峰_动作`：`Clear_top` → `Clear_top`（保留，因为它在文件内很常用）、`top_update` → `Top_Update`、`middle_update` → `Middle_Update`、`bottom_update` → `Bottom_Update`、`update_window_offset` → `Update_Window_Offset`。
- 布局宏统一 `UI_` 前缀：`start_x` → `UI_AREA_X0`、`middle_row_count` → `UI_MIDDLE_ROW_COUNT`。
- 删除未使用的 `get_child_nums`（原来放在头文件里，容易误用）。
- 已用脚本确认：这些旧名字在其他文件里**没有引用**。

### 6. 用宏 + 编译期断言管理 `child_count`

原来 `child_count = 8` 是手写魔法数字，加一项忘记改就越界。现在：

```c
#define MENU_COUNT_NODE1_PARAM  (8U)
...
.child_count = MENU_COUNT_NODE1_PARAM,
...
_Static_assert(MENU_ARRAY_SIZE(node1_param) == MENU_COUNT_NODE1_PARAM,
               "node1_param 项数变了");
```

以后加菜单项，忘记改数量会**编译失败**，而不是运行到一半踩内存。

---

## 二、修好的缺陷（都在两个文件内）

| # | 原来的问题 | 现在怎么处理 |
|---|---|---|
| 1 | 双击回主菜单没有清 `cur_stack_depth`，之后长按会跳回旧页面，多按几次栈满 | 双击时清零（你后来自己加的那行是对的，我保留并补了注释） |
| 2 | `UI_Init` 只复位 3 个字段；重复初始化会残留 `win_top / is_editing / 栈 / 下发状态` | `memset` 整个 `UI_Content`，并把 `s_send_* / s_fault_* / s_node*_manual_ok` 全部复位 |
| 3 | 顶栏用 `"%-9s"` 按**字节**补齐中文标题，时钟在不同页面间左右跳 8px | 标题区固定 3~87，时钟固定 x=88；标题变化时才清标题区 |
| 4 | 故障横幅每 500ms 整块重画一次，2Hz 闪烁；收到"清除"通知后可能残留铃铛/文字 | 同一等级只画一次；从横幅切回时钟时先清一次顶栏 |
| 5 | 条形编辑器的数值 `"100%  "` 变 `"0%  "` 时，右侧残留旧数字 | 改成固定宽度 `"%3d%-3s"`（6 字符），画之前先把数值区刷白 |
| 6 | 全部用 `sprintf`，没有长度保护 | 全部改 `snprintf`，缓冲区长度用 `sizeof` |
| 7 | `item_count == 0` 时旋转会 `% 0`，直接 HardFault；`child_count=0` 的子菜单也能进 | 旋转/单击/底栏都加了空菜单保护；空子菜单按下去不动作 |
| 8 | 光标理论上可能越界，然后 `cur_menu[cursor]` 读飞 | 旋转前把越界光标拉回 0 |
| 9 | 发送中还能再点"下发指令"：重复发帧、覆盖 `s_pending_cmd`、重置倒计时 | 动作入口加 `Send_Is_Busy()` 守卫，发送中忽略重复点击 |
| 10 | 先调 `CanCmd_*` 再 `Send_Begin`，若 ACK 在两者之间到达会被覆盖 | 改成"先登记 + 先进入 SENDING，再写邮箱" |
| 11 | 空闲时收到任意 CAN 帧也会弹出"下发成功"横幅 | `UI_Commit_Send_State` 在没有在途指令时直接丢弃结果（缓解，不是根治） |
| 12 | `Utf8_Width` 把所有非 ASCII 都按 3 字节跳，遇到 2 字节字符会越界读 | 按 UTF-8 首字节判断 1/2/3/4 字节，分别跳过 |
| 13 | 页码用 `"%8s"` 补空格再固定起点，位数变化时依赖"刚好 8 字符" | 用 `snprintf` 返回值算出实际宽度，右对齐到 156 |
| 14 | 应用层 `#include` 了 HAL 头、`stdlib.h`，实际没用到 | 删除；补上真正需要的 `flash_write.h`、`ecode.h` |
| 15 | `Is_Dashboard_Page` 等函数没有 `static`，也没有声明 | 全部 `static` + 文件顶部统一声明 |

---

## 三、修不了 / 这次故意没修的（需要动别的文件）

这些是**整条下发链路**的问题，只改菜单两个文件治不好。按影响排序：

### 1. ACK 没有过滤，任意帧都算成功（`can_app.c:80-99`）

```c
if (HAL_CAN_GetRxMessage(...) == HAL_OK) {
    printf("fifo_one:模式%d\n%dlux", ...);   // 中断里 printf
    extern void UI_Commit_Send_State(uint8_t state);
    UI_Commit_Send_State(2);                  // 2 = SEND_ST_OK
}
```

后果：

- 节点周期上报一帧 → 界面立刻"下发成功"；
- 等 node2 的 ACK 时来了 node1 的数据帧，会把 **node2 误解锁**；
- 5 秒超时链路基本失效。

**要改 can_app.c**：按 `StdId`（或帧内序号）只认对应的应答帧；删掉 `printf`（ISR 里阻塞 UART 很危险）；把结果投递到队列，由任务调用 UI。

### 2. 接口缺"哪条指令"（`menu.h` + `can_app.c`）

`UI_Commit_Send_State(uint8_t state)` 只有一个状态，没有指令号，`menu_core.c` 只能按 `s_pending_cmd`（最后发出的那条）猜。两条指令在途时必然对不上。

**建议改成**：

```c
void UI_Commit_Send_State(send_cmd_t cmd, send_state_t state);
```

协议层最好再加一个 `seq` 字段，ACK 原样带回。

### 3. 心跳只在"队列空闲 500ms"时执行（`app_display.c:135-143`）

```c
if (xQueueReceive(Ec11_QueueHandle, &ec11_event, pdMS_TO_TICKS(500)) == pdPASS) {
    UI_HandleEc11Event(...);
} else {
    UI_Periodic_Update(...);
}
```

连续转旋钮时 `else` 永远不执行：时钟不走、横幅不倒计时、**下发超时永远不触发**、参数一直锁着。

**要改 app_display.c**：事件处理和周期刷新解耦，用绝对 tick：

```c
TickType_t last = xTaskGetTickCount();
for (;;) {
    if (xQueueReceive(q, &ev, pdMS_TO_TICKS(20)) == pdPASS) UI_HandleEc11Event(&st7735_one, ev);
    if ((xTaskGetTickCount() - last) >= pdMS_TO_TICKS(500)) {
        last += pdMS_TO_TICKS(500);
        UI_Periodic_Update(&st7735_one);
    }
}
```

### 4. 参数从不写 Flash（`flash_write.c`）

`Param_Save_To_Flash()` 全工程只有定义处引用。界面改完参数，下电就丢；注释里写的"会掉电保存"目前不成立。

**要做**：

- 决定保存时机（下发成功后 / 退出编辑 N 秒后 / 单独的"保存"菜单项）；
- 不要在 UI 事件或中断里直接擦写：F407 擦一个扇区约 1 秒，且执行代码在 Flash 上会整机停顿；
- 用低优先级任务 + "脏标志"合并多次修改。

### 5. `s_send_tick` 的读改写竞争

`UI_Periodic_Update` 里 `s_send_tick--`，CAN 中断里可能同时把它写成 4 或 10，极端情况下丢一次更新。彻底解决就是第 1、2 条：中断只投递事件，倒计时全部在任务里做。

### 6. 节点复位后 UI 不知道

`s_nodeX_manual_ok` 是"一次性 ACK"，节点断电重启回到自动模式，UI 仍然认为它处于手动。需要节点周期上报状态帧，UI 用状态帧刷新，而不是只靠 ACK。

### 7. 发送 ID 疑似笔误（`can_app.c:40`）

`CanCmd_SendNode1Control()` 用的是 `0x211`，落在"节点→主设备"的接收段（0x210~0x21f）；而 node2 控制用的是 `0x120`（主→节点段）。注释里也写了"测试在"。请确认 node1 控制帧到底应该是 `0x111` 还是别的。

### 8. 工程层面的两个遗留

- `lcd_label[7][32]` 定义在 `function.c`，`menu.h` 只是 `extern`；而 `function.c` 里还有一套旧的 `U_display()`。建议把 `lcd_label` 移到菜单模块（或独立文件），删掉 `U_display`。
- 编码不统一：`menu_core.c` 是 UTF-8，`function.c`、`flash_write.h` 是 GBK。同一个工程里最好统一成 UTF-8，否则换编辑器就乱码。

---

## 四、需要你确认的行为变化

重构不是"纯格式化"，下面几处会改变实际观感/交互，复盘时请对照：

1. **发送中再按"下发指令"没有反应**（底部会显示"下发中..."）。这是有意的，防止重复发帧。
2. **空闲时收到 CAN 帧不再弹"下发成功"**。如果 CAN 层确实需要在空闲时汇报失败，要单独加接口。
3. **`UI_Notify_CAN_Fault(0)` 立即清除横幅**（原来是 4 秒后自然消失）。
4. **顶栏标题区固定 87px**：以后标题超过 5 个汉字会被裁掉/压到时钟，需要同时调 `UI_TITLE_AREA_X1` 和 `UI_TIME_X`。
5. **参数数值区固定 6 个字符**（`%3d` + 3 字符单位）：单位超过 3 字符会被截断。
6. **双击回主菜单会清空返回栈**：这是修复，不是退化。

---

## 五、怎么用这份代码复盘（建议顺序）

1. **先只看 `menu.h`**：把 `menu_item_t` 的 13 个字段抄一遍，在旁边写"谁填、谁读"。
2. **画菜单树**：`sys_main → node_sub → node1_param / node1_detail → node1_control`，标上每层 `MENU_COUNT_*`。
3. **看第 5 节的表**：对照 `sys_main`，确认 `children` 和 `child_count` 怎么指向下一层。
4. **看第 9 节 `Middle_Update`**：先看它怎么分"看板/列表"两种情况，再看单行怎么画。
5. **看第 11 节四个事件函数**：每个函数只做一件事——改 `UI_Content`，然后重画受影响区域。
6. **最后看第 4 节门禁**：把 `Is_Param_Locked` 的 6 个判断抄成真值表，和代码逐条对。

配合 `menu-core-review-and-notes.md` 里的：

- 3 个状态机图
- 10 条不变量
- 12 条自测用例
- 6 个破坏性实验（改 `UI_MIDDLE_ROW_COUNT`、注释 `Update_Window_Offset` 等）

---

## 六、验证结果与替换方法

### 已验证

- `arm-none-eabi-gcc -Wall -Wextra -std=gnu11 -fsyntax-only menu_core.c`：**通过，0 warning**。
- 菜单表数据逐项对比（脚本解析 `.title/.type/.children/.child_count/.param_ptr/.min_val/.max_val/.step/.icon/.unit/.style/.is_mode_switch`）：
  除 `child_count` 从数字改成同值宏以外，**所有条目、顺序、参数指针完全一致**。
- 对外符号与 `menu.h` 一致；已确认其他文件没有引用被改成 `static` 的内部函数。

### 没有验证

- 没有在工程里整体编译/链接（怕动到你正在改的文件）；
- 没有烧板实测。建议替换后先在 IDE 里 Build 一次，再按自测清单走一遍。

### 替换方法

```powershell
cd C:\Users\sw\Desktop\Distributed-CAN-Monitor\Node_Master_Gateway_407\User\Application

# 1. 备份
Copy-Item menu.h       menu.h.bak
Copy-Item menu_core.c  menu_core.c.bak

# 2. 覆盖
Copy-Item C:\Users\sw\Documents\deepseek-harness\default-workspace\menu_refactor\menu.h       . -Force
Copy-Item C:\Users\sw\Documents\deepseek-harness\default-workspace\menu_refactor\menu_core.c  . -Force
```

回滚就是把 `.bak` 改回原名。

---

## 七、一句话总结

这次只做"菜单内部"的重构：**结构、命名、注释、可读性 + 15 个本地缺陷**。
但"下发/解锁"这条跨文件链路的 4 个根因（ACK 不过滤、接口无指令号、心跳不准、参数不落 Flash）**仍然存在**——代码能编译、界面逻辑更稳，但**不要据此认为下发功能已经可靠**。
