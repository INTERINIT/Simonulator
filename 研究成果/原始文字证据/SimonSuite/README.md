# 原始研究文字：README.md

> 早期记录，当前状态以专题汇总为准

# SimonSuite

IBM Simon 的 Link PC 原版软件保存、协议研究与兼容性验证项目。

## 当前结论

Link PC 不是联系人同步服务，也不通过 AMPS 拨号。Simon 的 Filer 启动
内置 Datalight `REMSERV.EXE v1.0K`，把选中的 DOS 盘通过底部外接串口
提供给 PC。PC 侧 `REMDISK.EXE` 把这个远程盘映射为一个 DOS 盘符，随后
可使用普通 DOS 文件操作。它传输的是磁盘扇区，不解释地址簿、邮件或日历。

已找到 ROM-DOS 6.22 介质中的原版 Datalight PC 端程序。因此目前不另造
一套冒充原版的 PC 软件，先保存原件并验证与 Simon 内置版本的兼容性。
**尚未找到 IBM/BellSouth 品牌的 Link PC 附件原始软盘或完整包装。**

已在独立 CPU 模拟中运行两端原始机器码：按 4800 stream 与
19200/38400/57600/115200 packet 参数测试的握手、BPB、介质状态、扇区读取及
断开全部通过。UART 调度及 DOS 读盘由合成环境替代，未测试真实串口、
写盘或 DOS 驱动安装。可复核的命令和范围见 `docs/PROTOCOL.md`。

本目录不是已经完成的现代 Windows 图形界面软件。原版 EXE 是 16 位
DOS 程序，不能在 64 位 Windows 中直接双击运行。当前 MAME 的外接
PC 串口路径也尚未实现，不能把它连接到 AMPS 交换机的 5555 端口。

## 目录

- `original/romdos622/`：从历史介质提取的原版程序，仅用于本地保存和研究
- `tools/verify_originals.py`：只读检查三个原件的大小与 SHA-256
- `docs/SOURCES.md`：来源、版本、证据和没有找到的部分
- `docs/LINK_PC.md`：功能、连接方式和模拟器当前限制
- `docs/HARDWARE.md`：PC Cable 共用接口、附件识别、串口切换和电气证据边界
- `docs/KEYBOARD.md`：外部 XT 键盘、热插拔、原版 BIOS 路径和测试范围
- `docs/PROTOCOL.md`：原始指令地址、帧格式、命令与兼容性测试范围
- `tests/`：可重跑的原始机器码验证，不内嵌 ROM

校验本地原件：

```powershell
python .\SimonSuite\tools\verify_originals.py
```

## 原版方案的使用条件

需要可以运行原版程序的 DOS 环境、PC 串口以及正确的 Simon Link PC
串口附件。不能把电话线 RJ11 适配器当作 Link PC 串口线，也不能未经
电气确认把 TTL 串口直接接到 Simon 的外接连接器上。

1. 先备份 Simon 数据，关闭 Phone Power
2. 在 Filer 选择 System Memory 或 Card Memory，然后进入 Link PC
3. 两端使用一致的串口速率；兼容性验证从 4800 波特率开始
4. DOS PC 端的示例命令是 `REMDISK /COM1 /B4800 /T10`
5. 以程序输出的新盘符为准；先用 `DIR` 和从 Simon 向 PC 复制文件验证
6. 退出时先在 DOS 端运行 `REMDISK /U`，再退出 Simon 的 Link PC

以上是原版工作方式说明，**不是已经通过实体 Simon 端到端测试的保证**。
特别注意：两个版本在 9600 的 packet 初始化存在差异；即使手动配置
两端 packet 参数后传输通过，也不能证明原版 `/B9600+` 可以正常工作。
暂不建议使用 9600。19200 可用 `/B19200+`，或从 4800 stream 开始验证。
原版映射盘允许写入；在实际连接验证完成前，不要对它执行格式化、修复
文件系统或批量删除。不会用下载包中的新版 REMSERV 替换 Simon ROM 原件。

## 在现有模拟器插拔电话线 modem 配件

先按 **Scroll Lock** 启用 MAME UI 热键，再按：

**Tab → Machine Configuration → External Connector → RJ11 Modem Adapter**

`Disconnected` 表示拔出；`XT Keyboard (ID pins open)` 表示改接键盘线（默认）。关闭菜单后可再按 Scroll Lock 禁用 UI 热键，
避免与 Simon 的 F9/F10 等按键冲突。这项设置可热切换，不需要重启。
RJ11 配件接入的是内置 COM2 数据/传真 modem 的模拟电话线路，不是新的
外置 COM3 modem，也不是 PCMCIA modem 卡。

Link PC 和 RJ11 配件在真机上使用同一个底部 33 针扩展接口，但接入的
信号和附件 ID 不同。按 Filer 原厂帮助称为 `PC Cable`，不再假设 PC 底座。
识别电阻、COM1 切换和 DSR 要求已确认；电压、实体针号及电缆内部转换器
尚未确认，详见 `docs/HARDWARE.md`。不要照诊断回环图制作连接线。

## 保存与发布

原版 Datalight 程序的版权仍属于原权利人，下载可得不代表已经开源。
`.gitignore` 排除了原版二进制和介质；不要把它们随研究源码发布到 GitHub。
本项目没有改写原版软件或用户卡。MAME 的键盘接口改动独立位于模拟器源码。
