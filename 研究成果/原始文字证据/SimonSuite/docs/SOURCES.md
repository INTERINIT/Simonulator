# 原始研究文字：SOURCES.md

来源路径：`SimonSuite/docs/SOURCES.md`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

# 来源与保存记录

检索日期：2026-10-15。

## 已取得的 PC 端原版核心

- 历史介质页面：https://archive.org/details/rom-dos-6.22
- 下载地址：https://archive.org/download/rom-dos-6.22/ROM_DOS_6.22.IMZ
- 介质为社区保存的 ROM-DOS 安装盘，不是 IBM/BellSouth Link PC 附件盘
- REMDISK 内部版本：`v6.22 (Revision 2.60.21)`，Datalight 1989-1998
- 介质文件时间：1998-10-15；这不是 Simon 固件中 1994 年的版本

| 文件 | 字节 | SHA-256 |
| --- | ---: | --- |
| REMDISK.EXE | 10747 | `086D84C21E7A4CA6713BFADACD10F3F6D46E2A9D5F385DBF34A81D5194E1F05C` |
| REMSERV.EXE | 9761 | `97B886236CA2B3F12CBCE4392EE2C3B412510936E70717CE758F3CE64594532D` |
| REMQUIT.COM | 106 | `580DAC3A2562750EBC5E89E7F0B4A1088A15C39823BC9569A9899F6B5BF100E1` |

`REMDISK` 才是 PC 客户端；`REMSERV` 是磁盘服务器；`REMQUIT` 是辅助程序。
新版服务器只作对照，不能覆盖 Simon 内置服务器。

## 原始文档

- IBM Simon 用户手册 83G9872：印刷页 59 说明 Link PC 用于接到个人电脑，
  细节随附件提供；印刷页 85 说明底部 33 针 I/O 连接器
- IBM Simon Service Manual：COM1 外接串口与 RF deck 共用；COM2 为内置 modem
- 原工程团队资料库：https://github.com/simoneer/history
- IBM US5619684A，图 2A–2H：附件识别电阻和 RS232/键盘/PSTN 电缆用途
  https://patents.google.com/patent/US5619684
  注意这不是生产线缆的完整电气图，未提供识别电阻值或可制造针脚表
- Datalight ROM-DOS 7.1 User's Guide，Appendix F：
  https://www.rtd.com/NEW_manuals/software/cpumodules/ROMDOS_manual.pdf
  此文档是后期版本，只用于确认产品用途，不作为旧版协议字节的唯一依据

本机原始文档位于 `D:\MAMESIMON\work\references\history\Technical_documents`。

## 直接固件证据

`FILERMSG.@US` 的原厂帮助描述 PC 可将选定存储器用作磁盘，并要求关闭电话
电源、接入 Link PC cable。Filer 的调用目标为 `c:remserv.exe`，包含
`/COM1 /S /B%s` 参数。Simon ROM 的 REMSERV 是 `v1.0K`，9857 字节。
详细地址和协议验证见本项目后续逆向测试记录，不通过修改 ROM 实现兼容。

## 检索边界

没有找到可确认的 Simon 品牌 PC-Link 完整销售包装、专用安装界面或软盘镜像。
找到通用原版核心不等于已找到完整品牌附件盘，也不等于实体机连接已经验证。
无法据此断言整套附件软件已经失传。
