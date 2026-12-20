# 原始研究文字：KEYBOARD.md

来源路径：`SimonSuite/docs/KEYBOARD.md`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

# 外接 XT 键盘实现与使用

2026-10-15 的模拟器已用外部接口键盘代替 `GENERIC_KEYBOARD` 和直接写
BIOS BDA 的旧实现。源码位于 `mame/src/mame/ibm/simon.cpp`、`simon_kbd.h`
和 `simon_kbd.cpp`。共享 `pckeybrd.cpp` 仅补上复位清理持键状态。

## 使用

启动仍停留在原版 NAV，不会自动 Exit NAV。默认插入键盘转接线。
需要命令提示符时，用户自行使用 SMTS 的 Exit NAV；不是键盘设备替用户
退出系统。原应用是否处理物理键盘，由原版应用自身决定。

先按 Scroll Lock 临时启用 MAME UI，然后：

`Tab → Machine Configuration → External Connector`

- `XT Keyboard (ID pins open)`：接入，默认
- `Disconnected`：拔出
- `RJ11 Modem Adapter`：替换成电话线配件，键盘同时断开

退出菜单后按 Scroll Lock 恢复 UI disabled，避免 MAME 热键干扰。
F7/F8/F9/F10 仍是音量减/音量加/旋转/电源；PgUp/PgDn 仍控制音量。
它们不再同时发给 XT 键盘。外键盘的小键盘 9/3 保留，外键盘 F7–F10
可通过 Input Settings 另行绑定其他主机键。

## 数据路径

主机按键 → XT make/break 扫描码队列 → KBDCLK/KBDATA → VG230 串行接收
→ 60h 数据锁存与 IRQ1 → 原始 BIOS INT09 → 原始 INT16 / DOS。

- VG230 index 08h 的 bit3=1、bit2=0 才接收 XT 数据
- 60h 读取不会消费新字节；61h bit7 清数据和 IRQ1
- 61h bit6 控制时钟抑制；长时间拉低后释放请求键盘自检
- 不实现 AT/PS2 的 8042 命令或 `FA` 应答
- 外设使用 MAME 的 PC 扫描码/重复键模型，不需要额外 IBM 键盘 ROM
- 不再按文本/图形显示模式绕开硬件，程序自己决定是否使用输入

这仍是高层键盘外设模型，不是原装附件微控制器 ROM 的逐指令模拟。
10 kHz 串行时钟、2 ms 帧间隔、20 ms 复位门槛为 XT 模型参数，未用
实体 Simon 键盘线测量校准。满接收锁存器的 DATA 握手参考 PC/XT；
VG230 的具体引脚时序也尚未进行逻辑分析仪验证。

## 默认 ID 引脚为何悬空

专利针名、维修手册与生产 ROM 的附件码有尚未消除的冲突，详见
`HARDWARE.md`。按专利键盘电阻图直接组合会让此 ROM 走服务卡启动。
因此默认是只接键盘电源/地/时钟/数据、ID 不接电阻的转接线模型，
并非宣称已经复刻原装键盘附件。它保持普通 NAV/软件卡冷启动，不修改
原 ROM，也不伪造 BIOS 内存。该说明不能作为实体线缆制作针脚图。

## 验证

隔离测试脚本位于 `work/analysis/keyboard-connector-20261015/`：

- `prove_rom_irq1.py`：原 BIOS 指令对 make/break、Shift、Ctrl、Enter、
  E0 方向键的转换与 61h ACK；以合成 I/O 驱动，不代表整机测试
- `run_integration.ps1`：复制一张测试用 SMTS 卡，冷启动、原生触摸
  进入 SMTS/Exit NAV、输入 `echo XT_OK`，拔出后确认无扫描码，重插后
  输入 `echo REPLUG_OK`；不会使用或覆盖用户正在使用的卡
- `run_boundary.ps1`：独立寄存器/存档/按键映射边界测试
- `phone_smoke.lua`：普通启动后原生触摸打开 Phone Power 并验证待机

测试自己的 Exit NAV 操作只存在于隔离脚本，不在模拟器启动逻辑里。
