# 底部接口、键盘与 Link PC

33 针接口附件识别、键盘数据路径、内部 modem/RJ11 路由与 Link PC 应分别研究。外置键盘属于独立设备模型；不能通过按宿主键直接改写原版文本控件来声称实现硬件键盘。

Filer 的 Link PC 实际运行 REMSERV，对 PC 提供选定 DOS 盘的扇区级磁盘访问，并不直接同步联系人/日历数据库。原版帮助要求关闭 Phone Power，选 system memory 或 memory card，Link PC 期间闹钟与低电量提示可能延后。

2026-10-15 的原机器码局部执行：Datalight REMDISK v6.22 与 Simon REMSERV v1.0K 交换握手、参数、介质状态和扇区读取。测试替代 UART 调度、ACK 与 DOS 磁盘，使用合成扇区，没有写真实磁盘、接实体串口或连运行中的 Simon。4800 的流模式及较高速 packet 模式的具体细节见附录；不要把模拟 CPU 局部测试写成实体同步完成。

Android 新增虚拟同步座接入状态与无线/有线选项，以及宿主桥接代码。这些界面/传输接口不自动赋予 Android USB gadget CDC-ACM 能力：普通应用能否把 USB-C 暴露为电脑串口受系统 gadget/权限支持约束。独立电脑同步软件与完整数据库语义同步仍需开发/验收。源码有能力的部分与未完成目标必须分开写。

端口/附件电气和键盘线序的所有具体假设保留在原始 HARDWARE、KEYBOARD、pc-cable RESEARCH 笔记中。未有真机测量的数据标为推断，不应据此直接制作可能不兼容的供电线。
