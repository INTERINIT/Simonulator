# 原始研究文字：PROTOCOL.md

来源路径：`SimonSuite/docs/PROTOCOL.md`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

# Link PC 协议与原版兼容性证据

研究日期：2026-10-15。结论：找回的 Datalight `REMDISK.EXE v6.22
(Revision 2.60.21)` 能与 Simon 内置 `REMSERV v1.0K` 交换握手、磁盘参数、
介质状态及扇区读取命令。这一结论来自双方原始机器码在 Unicorn 中的实际
执行；不是根据名称或后来版本的手册推定。

测试替代了 UART 中断调度、握手 ACK 和 DOS 磁盘服务，使用合成扇区。
没有运行 DOS 安装程序，没有写真实磁盘，没有改 ROM，没有连接正在运行的
Simon 实例。**物理串口、MAME 的 COM1 外置接口和完整 DOS 环境的端到端连接
尚未验证。** 原版 PC 驱动已经存在，因此不必重写协议兼容的替代驱动。

## 证据文件与地址约定

| 文件 | 字节数 | SHA-256 |
| --- | ---: | --- |
| Simon ROM 转储 `REMSERV.EXE` | 9857 | `a46eb08c5e1caa24f3f9839c79ded4aecbe65f393765c1c12c40d9f233c5d03d` |
| ROM-DOS 6.22 `REMDISK.EXE` | 10747 | `086d84c21e7a4ca6713bfadacd10f3f6d46e2a9d5f385dbf34a81d5194e1f05c` |

Simon 原件默认路径为工作区内
`work/analysis/smts-dump-copy-c-20261003-115401/extracted/DUMP/C/REMSERV.EXE`。
原件不是该项目的源码，也没有嵌入验证脚本。找回的 PC 驱动来源见
[SOURCES.md](SOURCES.md)。不能把下载盘里的另一份 `REMSERV.EXE` 传给旧版
Simon 验证器；脚本校验 SHA-256 后才会执行已定位的函数。

下文 EXE 地址都是 **MZ 加载映像相对偏移**。两个文件的 MZ 头均为 `0x200`
字节，故文件偏移 = 表中偏移 + `0x200`。Simon 的数据段位于加载映像
`0x1DE0`，客户端数据段位于 `0x2070`；`DS:xxxx` 为各自数据段偏移。

## 功能与程序路径

Filer 不是同步数据库。它运行 `C:REMSERV.EXE`，选中 `B:`（system memory）
或 `D:`（memory card），使用 `/COM1 /S /B速率`，并提供 `/X300,339
/Y10,60` 使返回箭头触摸可以结束服务器。资源里另有 A:/C: 的扩展菜单。

可在既有只读运行快照
`work/analysis/native-control-catalog/capture-extra/filer-system-memory-1m.bin`
的线性地址 `0x73B7C` 附近核对 `c:remserv.exe`、`115`、`57600`、`38400`、
`19200`、`9600`、`4800`、`B:`、`D:`、`A:`、`C:`、`/COM1`、`/S` 字符串。
该快照保存了解包并重定位后的 SELECT 程序，旧的 SELECT4.EXE 静态解包文件
有字符串重定位污染，不应拿它的所有字面串当作原始文本。

`FILERMSG.@US` 的原始帮助明确说 PC 将选中的 memory 当作磁盘使用；同时
要求关闭 Phone Power、插好 Link PC cable，并告知 Link PC 期间闹钟及低电量
警告延后。串口可读写整个被选中的 DOS 盘，联系人/日历/邮件格式不在该协议内。

## 串口与帧

Simon `0x162C` 初始化 UART。COM1 基址 `0x3F8`，COM2 为 `0x2F8`；Filer
固定选择 COM1。默认 line-control 为 `3`，即 8 data bits、no parity、1 stop
bit。`0x16F4` 写 MCR `0x0B`，`0x10AC` / `0x1204` 检查 MSR bit `0x20`
（DSR）。附件接线/仿真仍需满足这些硬件条件。

每个消息的最后一字节是 `(-sum(payload)) & 0xFF`。负载加该字节的总和模
256 必须为 0；长度字段不参加校验。接收器验证后返回去掉校验字节的长度。

**低速 stream 模式：** `u16le(payload长度 + 1) | payload | checksum`。
Simon 编码在 `0x11F5`，解码在 `0x109A`；PC 编码在 `0x1A6A`，解码在
`0x1939`。例如 `B` 请求为 `02 00 42 BE`。

**packet 模式：** 先给整个负载加同样的 checksum，再分成小块。每块发送
1 字节长度，接收方先返回 `00` ACK，发送方再发这一块的数据。满块之后，
接收方再发一个 `00`，允许下一块开始。短于最大块长的块结束消息。这里的
`00` ACK/空块属于传输层，不是 `D` 等应用命令。

| 速率 | UART divisor | 最大块长 |
| ---: | ---: | ---: |
| 9600 | 12 | Simon 为 5；1998 PC 版未初始化，见下文 |
| 19200 | 6 | 10 |
| 38400 | 3 | 21 |
| 57600 | 2 | 32 |
| 115200（命令行写 `/B115`） | 1 | 64 |

高于 9600 时最大块长 = `floor(64 / divisor)`。Simon `0x1743`、PC `0x0981`
直接证实；9600 是两个版本的分歧。
packet ISR 的 Simon `0x1552` 会读长度、发送 ACK、收指定长度的数据；
`0x1328` 将完成的块交给消息解码器。PC 对应 `0x06FE`、`0x1B7F`。

**9600 存在实际兼容限制，不建议使用：** Simon `0x0665` 实际按
`baud >= 9600` 强制 packet（尽管帮助写的是 higher than 9600），1998 PC
客户端默认只在更高速率启用。即使 PC 显式加 `/B9600+`，客户端 `0x0981`
的 9600 分支仍在返回 divisor=12 后直接退出，没有写 `DS:112E` 最大块长；
首次初始化时它保持 0。Simon 对应函数会正确写 5。测试执行了双方原始
初始化函数并确认这一差异；不能用测试中人为设置块长为 5 来宣称原版
9600 设置可用。请选择 `/B19200+` 或双方 4800 stream。

两版还共享一个历史边界问题：当最后剩余数据加 checksum **正好等于**
最大块长时，发送器将长度减 2 后就返回，少发两字节。Simon `0x12B9`、
PC `0x1B18` 可复核。验证器用 19200 下 9 字节负载复现该问题。标准消息长度
（1、2、5、26、513、517 字节）在常用设置中不触发它，不应据此设计任意
长度的新命令。

## 会话、命令与数据

1. PC 先发一个**未封装**字节 `DA`
2. Simon 等待函数 `0x08C2` 识别 `DA`，切换接收模式，发送负载 `25`
3. 之后 PC 可发一个或多个命令
4. PC 发 `D` 结束本次会话；服务器回空消息，继续等待下一次 `DA`

stream 的握手回复是 `02 00 25 DB`。packet 的回复顺序是
`Simon: 02` → `PC: 00` → `Simon: 25 DB`。PC 原码 `0x1057` 发送 `DA`。
`D` 的空消息在 stream 为 `00 00`，packet 为 `00`；它不含 checksum。

| PC 负载 | Simon 回复负载 | 原码依据 |
| --- | --- | --- |
| `B` | `b` + 25 字节 DOS BPB | Server `0x0A51`；PC `0x1191` |
| `C` | `c` + 1 字节介质状态 | Server `0x0A17`；PC `0x1189` |
| `R` + `u32le sector` | `r` + 一个扇区 | Server `0x0B1F`；PC `0x1213` |
| `W` + `u32le sector` + 一个扇区 | `w` | Server `0x0BDF`；PC `0x1269`；仅静态分析 |
| `D` | 外层循环发送空消息 | Server `0x0A77`、`0x07CB`；PC `0x11C7` |
| `X` | `x`，随后安排服务器退出 | Server `0x0A81`；PC `0x0FE5` |

命令分发表直接存放在 Simon `0x0B07`：`42 00 43 00 44 00 52 00 57 00
58 00`（B/C/D/R/W/X），后跟六个 handler 地址。

BPB 获取函数 `0x0C72` 先读绝对扇区 1。若介质描述符为 FE/FF，采用内置
旧式软盘参数；一般路径再读扇区 0，取 boot sector 偏移 11 开始的 25 字节。
首字段是 bytes-per-sector；典型值 512。`C` 回复 FF 代表首次访问，00
代表需要刷新介质信息，01 代表未变。服务器约两秒无流量会标记需刷新。

`R` 的扇区号为四字节小端，调用 DOS `INT 25h` 的扩展绝对扇区读取，固定
count=1。`W` 调 DOS `INT 26h`；这说明 PC 实际获得块设备写能力。
静态分析发现 `e` + 16 位错误码路径，但错误/重试行为没有作为本次兼容
结论的一部分，且旧版 R/W 错误传播存在值得继续验证的分支。

## 可重跑验证

Python 3 与 `unicorn` 足够执行验证；`capstone` 仅反汇编工具需要。
当前工作区已有 Unicorn 副本，脚本可直接使用；在其他工作区可正常安装依赖：

```powershell
python -m pip install unicorn capstone
python .\SimonSuite\tests\link_reverse_verify.py
python .\SimonSuite\tests\link_reverse_compat.py
```

没有旧工作区转储时，显式提供自行获得的原件：

```powershell
python .\SimonSuite\tests\link_reverse_verify.py --server C:\dumps\REMSERV.EXE
python .\SimonSuite\tests\link_reverse_compat.py --server C:\dumps\REMSERV.EXE --client .\SimonSuite\original\romdos622\REMDISK.EXE
```

`link_reverse_verify.py`：执行原始 Simon 握手、checksum 解码、packet 编码、
UART ISR、BPB/介质/扇区读取以及会话终止函数。所有磁盘内容来自内存字典。

`link_reverse_compat.py`：加载双方原始 EXE，执行 PC 的 `0x1013` 完整命令
事务及双方的真实编解码函数。将 PC 编码得到的字节送入 Simon 原码解码器，
将 Simon 编码得到的回复送回 PC 原码解码器。验证 PC 最终内存中的 BPB、
状态和 512 字节扇区全部一致。每组事务均经过 `DA → 命令 → D`。

已通过配置：4800 stream；19200、38400、57600、115200 packet。
测试还执行双方原始波特率初始化函数，而不是直接假定块长。
9600 的原始初始化检查已执行并记录为上述兼容限制，未列为通过配置。
使用扇区号 `0x12345678` 和非全零的 512 字节数据验证小端地址和完整内容。
脚本拒绝发送 `W`，也没有模拟 `INT 26h` 写盘实现。

硬件替代部分必须理解为测试边界：UART ACK、收包完成通知和会话硬件
save/setup/restore 被队列/存根替代；DOS 绝对读取由合成磁盘提供。它证明
**历史客户端与固件的命令/帧兼容**，不证明实体电缆或 MAME 外接串口已可用。

查看对应原码（示例参数为十六进制加载映像偏移）：

```powershell
python .\SimonSuite\tests\link_reverse.py 8c2 b1f
python .\SimonSuite\tests\link_reverse.py --file .\SimonSuite\original\romdos622\REMDISK.EXE 1013 1269
```
