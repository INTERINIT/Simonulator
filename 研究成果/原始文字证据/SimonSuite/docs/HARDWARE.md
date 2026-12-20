# 原始研究文字：HARDWARE.md

来源路径：`SimonSuite/docs/HARDWARE.md`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

# PC Cable、RJ11 与键盘：外接接口证据

研究日期：2026-10-15。本文区分原厂证据、模拟器实现与尚未验证的实体接线。

## 同一个物理接口：已证实

原厂 `Simon Service Manual` PDF 第 31 页（页脚 B2981-31）的
External Wrap Diagnostics 将外接键盘、COM1 串口、外部电话连接、附件
识别脚及电源列在同一个 External Connector。图中有 TXD/RXD、
CTS/RTS/DSR/DTR/DCD 等串口信号，以及 TRANS/MIC/AVREF/OHREL# 等电话
信号。图里的测试分组编号不能直接当作制作连接线的针脚编号。

同一手册 PDF 第 32 页（B2981-32）写明 COM1 在 RF deck 与 External
Connector 之间切换；切换前屏蔽 IRQ4 并保存状态，返回 RF 前恢复。
同页说明 ID0/ID1 接 VG230 GPIO0/GPIO1，ID2 可从 I/O 0171h bit 3 读取。

用户手册 `Simon Users Manual - 83G9872` 印刷第 85 页（PDF 第 48 页）
进一步明确，底部 PCMCIA 槽下方为 **33-pin input and output connector**，
用于可选附件线缆。它不是 PCMCIA 卡槽本身。

因此 PC 串口线与 RJ11 电话线配件在手机上占用的是同一物理接口，
但连接不同信号，并具有不同附件识别值。

## 使用 PC Cable，不再假设 PC 底座

83G9872 印刷第 8-11 页（PDF 第 10-11 页）把随附躺式底座称为
`battery charger`，说明整机连电池充电、也可只放电池充电，未说明 PC
数据转接功能。印刷第 59 页只说 Link PC 可通过可选配件连接电脑，
详细资料随附件提供。

固件 `FILERMSG.@US` 使用 `Link PC cable` 的称呼。用户也已明确以系统
帮助的 PC Cable 为准。本项目据此还原电缆连接，不再把充电底座假设为
PC 同步底座。电缆内部是否包含电平转换硬件，仍需另行确认。

## PC Cable 的识别：已有一手电路证据

IBM [US5619684A](https://patents.google.com/patent/US5619684) 图 2C 和正文
明确描述 RS232 interface cable：在 ID0 与 ID2 处设置下拉电阻，ID1
保留高电平。这与原版 Filer 等待附件值 `010b` 一致。识别不是通过
COM1 交换一个特殊字符串，也不需要给 Simon RAM 直接写入附件状态。

专利没有给电阻值，不应将“下拉电阻”擅自改成真机上的直接短接。
无附件时三个输入都被上拉为高。专利图中的 ID0/ID1/ID2 顺序和固件
数值的高低位必须分别核对，不能仅凭印刷二进制字符串套用。

原版 BIOS 文件偏移 `C0CBh..C0FFh` 实际采样公式为：

```text
attachment = (VG230[33h] & 3) | ((IN(0171h) >> 1) & 4)
```

它将结果写入 `EF00:009B`，即 A000 返回状态块 `EF00:0090` 的 `+0Bh`。
A000/A008 都会重新读取这些输入。

## 真正连接到 PC 时还需要哪些信号

原版 Simon `REMSERV.EXE v1.0K` 的机器码表明：

- COM1 默认 8N1，MCR 写 `0Bh`，即 DTR、RTS、OUT2 置位
- 收发消息前要求 MSR 的 DSR 位为 1
- 发送每个字节等待 LSR 的 THRE，不是逐字节等待 CTS
- 找到的 1998 年 REMDISK `/H` 选项也实际检查 DSR，不应误称为已证实的 RTS/CTS 流控

具体位置（EXE load-image 相对地址）：REMSERV `16F4h` 初始化 MCR，
`10ACh`、`1204h` 检查 DSR，`18B6h` 等待 THRE。仅有 TX/RX 字节通道而
DSR 保持低电平，原版 Simon 服务器就不能正常交换消息。

这些证据仍不确定零售电缆是交叉 DTR/DSR，还是使用了其他检测电路。
维修手册的 wrap plug 是诊断回环头，不是 PC Cable，不能照抄其接法。

**尚不能给出安全、可制造的真机线缆接线图。** 缺少生产版 33 针正式
针号和观察方向、连接器侧电压、驱动器位置、识别电阻值及原装控制线接法。
“RS232 cable”说明 PC 端用途，不能证明 Simon 33 针端可以直接承受
双极性 RS232 电压，也不能证明它可以直接接 3.3 V/5 V TTL USB 串口。

下一步实物验证应是取得原装附件说明/电路，或测量原装电缆的通断、
内部元件与信号电压，再确定转换器和接线；目前不要尝试接入真机。

## 固件中的附件识别与 COM1 路由：已定位

本机既有解包/重定位快照：
`work/analysis/native-control-catalog/capture-extra/filer-system-memory-1m.bin`。
以下为该快照的**线性地址**，不是所有开机实例的固定地址。

| 地址/范围 | 实际指令行为 |
| --- | --- |
| `6CA24h..6CA34h` | 取 RF 状态块 `+0Bh`，AND 7，比较是否为 2，否则返回等待 |
| `6CA36h..6CA49h` | 读 `0172h`，OR 4，再写回：bit 2 置 1，切到外接串口 |
| `6CB37h..6CB4Bh` | 读 `0172h`，AND FBh，再写回：bit 2 清 0，返回 RF deck |

根代理另外对这些范围进行独立反汇编核对。结合原厂服务手册，可确定：

- Link PC cable 的 `ID2:ID1:ID0 = 010b`
- 当前已逆向的 RJ11 电话配件为 `000b`
- COM1 外接路由由 `0172h bit 2` 控制，不是 GPIO33h 的附件 ID 位

这些是功能/逻辑层证据，不足以单独推定接口电压或制造安全的实物线缆。

## 当前 MAME 源码中的缺口

`mame/src/mame/ibm/simon.cpp` 的 COM1 `uart1_w()` 无条件将发送字节交给
`rf_receive_byte()`；尚无按 `0172h bit 2` 选择的外接 PC 数据路径。
`simon_cellular`/bitbanger 是 AMPS 交换机接口，不是 PC Link 裸串口。
即使借用 `I XX` 调试注入或观察发送字节，RF 解析器仍会参与，存在副作用。

新的 `External Connector` 菜单把键盘线、RJ11 和未连接统一到一个接口。
PC Cable 完整收发路径尚未建立，暂不提供一个只有识别值却不能通信的
PC Cable 选项。PC 串口不是内置 modem 的 COM2，也不能使用交换机 `M`
数据命令冒充。

合理的后续实现应是：同一接口选择“未连接 / RJ11 / PC Link”等互斥
附件；提供独立主机串口端点；按真实 mux 状态路由 COM1 收发；同步实现
MSR/MCR、IRQ4 保存恢复，避免外接模式下 RF 事件污染串口。
不能把 PC Link 与 RJ11 做成两个可同时插入的独立插槽。

## 当前已可操作的 modem 配件

启动参数默认 `-noui_active`。先按 **Scroll Lock**，再按
**Tab → Machine Configuration → External Connector**：

- `RJ11 Modem Adapter`：接入 RJ11 电话线配件，同时拔下键盘线
- `Disconnected`：拔出
- `XT Keyboard (ID pins open)`：接入外接 XT 键盘转接线，识别脚不接电阻

退出菜单后再按 Scroll Lock，可重新禁用 MAME UI 热键。这个菜单已支持
热切换；它不是 PC Link 开关。选择 RJ11 后键盘停止输入属于同一接口的
正常互斥行为，触摸与机身按键仍可操作。

## 键盘识别资料存在矛盾：不能直接套用专利针名

专利图 2D 将 keyboard 标为附件 3，画的是仅 ID0 下拉；图 2G 的编程
附件 6 则仅 ID2 下拉。按维修手册的 GPIO 命名与上面的实际 BIOS 打包
公式组合，前者会得到数值 6，后者得到 3。然而原 ROM `BFBBh` 在 ID=6
时设置 `EF00:00BD=1`，`F8FF9h` 根据它更换 INT13 分发表，改从服务卡
启动。实际默认接 ID6 冷启动测试中，普通应用卡及空槽均不能正常进 NAV。

这可能涉及资料版本或引脚命名差异，尚未找到生产附件图解决冲突；不能
反过来仅凭“3 可启动”就声称拉低哪根实体脚已确认。

目前默认键盘模型因此明确是 **ID 脚不接电阻的 XT 转接线**，只模拟
KBDVCC/GND/KBDCLK/KBDATA 路径；ID 输入仍上拉为 7。它不假扮已验证的
原装零售键盘线，也不修改 ROM 的服务启动判断。数据确实走串行扫描码、
VG230 60h、IRQ1 和原版 BIOS；已经删除旧的 ASCII→BDA 内存注入。
更详细的实现和测试范围见 `KEYBOARD.md`。

## 本轮检索边界

原作者公开资料库没有 PC Cable 专用附件说明或生产电路。
[RR Auction lot 244](https://www.rrauction.com/auctions/lot-detail/350693607310244-ibm-simon-personal-communicator-the-first-true-smartphone/)
描述过一套未拆封 PC connectivity kit，但公开照片/文字不能提供所缺的
电气信息。这是可进一步追查原装附件的线索，不是真机兼容性证明。

## 原始文档位置

均在 `D:\MAMESIMON\work\references\history\Technical_documents`：

- `Simon Service Manual.pdf`
- `Simon Users Manual - 83G9872.pdf`

原作者团队的公开保存库为 https://github.com/simoneer/history 。
本项目只记录研究结果和地址，不复制整份 ROM、用户内存快照或手册。
