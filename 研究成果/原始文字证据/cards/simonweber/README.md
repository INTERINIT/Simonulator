# 原始研究文字：README.md

来源路径：`cards/simonweber/README.md`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

# SimonWeber 0.2

IBM Simon 的实验性网页浏览器，使用原版 NAV 的标题栏、时钟、按钮、帮助和 Dock；地址编辑调用系统 PCE 编辑器及原生屏幕键盘，不自行绘制仿制控件。

## 启动与操作

1. 在项目根目录单独运行 `Start_Switch.bat`，启动 AMPS 交换机。
2. 再运行 `Start_SimonWeber_Card.bat`，加载独立的 `simonweber-1800k.bin` 软件卡。
3. 进入 Simon 的 **Mobile Office → Card Apps**。原厂卡入口仍叫 Card Apps，打开后标题为 SimonWeber。

卡容量为 1.8 MB（1,835,008 字节），与 SMTS 卡独立。两者都使用原厂入口 `D:\CARDTOOL.EXE`，不要直接合并或相互覆盖。启动脚本直接使用此卡，网址和连接模式会保存在卡上。

| 控件 | 功能 |
| --- | --- |
| Refresh | 按当前模式拨号、加载选定地址，然后挂断；默认地址为 `http://simon.local/` |
| MENU → URL | 原版圆角按钮；进入原生编辑器，修改完整 `http://` 或 `https://` 地址，按 Done 后自动拨号访问，无需再按 Refresh |
| MENU → Connect | 按 Auto → AMPS → RJ11 → Auto 循环选择并显示说明；本按钮不立即拨号 |
| Prev / Next | 上一页 / 下一页正文，不是网页访问历史 |
| MENU → Links | 依次将当前页面识别到的链接设为当前地址，再按 Refresh 打开 |
| MENU → Forms | 打开当前页面首个 GET / POST 表单；点字段按钮切换字段，Edit 调用原版键盘，Submit 才真正发送 |
| 正文下划线链接 | 直接点击文字访问；换行后的每一段都可点击，分页、全屏和字号变化会重新计算范围 |
| 正文输入框 | 直接点击调用原版键盘；Done 回到同一网页并定位该字段，密码在网页上显示为星号；按正文 Submit / Send 才提交 |
| Full | 隐藏 / 恢复原版标题时钟和 Dock；开启时采用 Phone Power 同样的加粗选中边框 |
| Large Text（全屏） | 开启 / 关闭大字，使用两档真实 ROM 字号并按像素宽度重新排版；加粗边框表示已开启 |
| 顶部状态区 | 网址在进度条上方、紧凑排列；普通模式在标题下，全屏在屏幕顶端；进度为真实接收字节数 |
| Dock | `?` 打开原生帮助；电话图标进入电话；Mobile Office 图标回到 Mobile Office；菜单中的返回箭头返回正文 |

普通阅读界面保留 Refresh、Prev、Next、MENU、Full 五个原版 Phone A1 样式按键。全屏移除滑杆，六个按键收到底部两行：Prev / Next / MENU，以及 Refresh / Large Text / Full，为正文增加空间。Large Text 标签在窄键上分两行显示；关闭全屏不会重置所选字号。普通阅读区保留完整边框，全屏阅读区取消边框和左右留白，正文按全屏可用宽度重新换行。

MENU 使用原版 Phone Menu 的纵向纸张菜单，提供 URL、Links、Connect、Forms；URL 使用原版圆角矩形控件。菜单不再另设 Back，统一用 Dock 返回箭头：表单 → 菜单 → 阅读页。菜单作为独立页面显示原生标题、时钟和 Dock；从全屏进入也相同，并保留阅读模式和字号。Prev / Next 是正文分页，不是访问历史；字号变化后重新从正文第一页显示。

顶部进度条采用原版 Filer 的实现方式：NAV 细边框对象，加 `INT 99h / AX=05h` 的内部清除与实心填充服务。不是自行绘制的仿制位图；改变的是位置、宽度，以及由网页接收字节数计算的填充比例。

默认模式是 **Auto**，每次按 Refresh 时通过原厂 BIOS `INT 15h / A000h` 读取配件识别码：识别到 RJ11 配件（ID 0）时走有线电话，否则走 AMPS。也可用 Connect 强制选择 AMPS 或 RJ11。默认服务号码是 **5551003**。号码保存在卡内 `WEBNUM.TXT`，网址在 `WEBURL.TXT`，模式在 `WEBMODE.TXT`。编辑网址会重新启动浏览器，当前已下载页面不会保留。拨号和传输需等待，2400 bit/s 下较长页面需要数十秒。拨号、等待响应头时进度保持 0；收到 Content-Length 后按实际正文接收字节推进，不使用假计时动画。

## 在模拟器中插拔 Modem 配件

启动脚本默认关闭 MAME UI 热键。先按 **Scroll Lock** 启用 UI，再按 **Tab → Machine Configuration → RJ11 Modem Adapter**，选择 `Connected`（插入）或 `Disconnected`（拔出）。退出菜单后，可再次按 Scroll Lock 关闭 UI 热键，避免与 Simon 的功能键冲突。

此项模拟的是连接原机内部调制解调器与电话线的 **RJ11 配件识别引脚**，不是 PC 存储卡，也不是新增外置 COM3。原厂 BIOS 在下次采样时读取新状态，无需重启；Auto 模式在下次 Refresh 时重新选择路线。请在一次传输结束、已经挂断后再切换，**不要在拨号或传输中插拔**。模拟器内两种路线都仍使用配套交换机的 5551003 网关服务。

## 网络能力与限制

这是“拨号串行 HTTP 网关”，**不是 Simon 上的 PPP / SLIP / 完整 TCP/IP 或 TLS 实现**。客户程序经 Simon 电话 BIOS 和内部调制解调器传送 HTTP 请求；网关负责 DNS、互联网 HTTP(S) 请求及现代 TLS。HTTPS 证书由网关验证，但 Simon 到网关的拨号链路是明文，不能视为端到端 HTTPS。

当前支持 GET、简单 HTML 转 ASCII 文本、分页、最多 8 个链接，以及首个 GET / POST 表单（最多四个 text/password/hidden 字段）。POST 使用 `application/x-www-form-urlencoded`，保留 action 网址自身的查询参数，编码后的请求体上限 1018 字节；不支持文件上传、multipart 或 JavaScript 提交。只有明确按 Submit / Send 才提交；编辑字段不会提交，失败不自动重试，Refresh 只做 GET，不重发 POST。网关为每台话机隔离保存内存 Cookie，同话机挂断重拨仍保留登录会话；退出交换机或断开模拟器连接后清除。重定向后的最终地址用于解析相对链接，JSON 错误按纯文本显示。每次接收正文上限为 8192 字节；无图像、JavaScript、CSS 布局或中文字体。可先测试 `http://simon.local/`、`http://simon.local/about` 和 `http://simon.local/test`。

远东在线可从 `https://ydzx.panretro.com/user/login` 开始。公开登录页有英文标签，通讯菜单为英文；真实聊天室需要账号。直接点正文的账号/密码输入框，Done 返回，再点 Submit；也可使用 MENU → Forms 备用入口。首次编辑会显示原版键盘的安全限制提示，点提示页内的返回箭头后进入键盘。表单编辑不会自动提交。登录后点击主页昵称进入设置，再点 English 可选择英文。中文内容仍以占位符显示；可选中文字库研究未装入发行卡。默认自动化测试只使用虚构账号；`test_live_login.py` 是需要明确授权并从 stdin 提供凭据的可选测试，不会发送聊天消息，也不保存截图、内存转储或凭据日志，测试结束删除临时卡及 NVRAM。

空白输入框会交给原版 PCE 一个空的 CR/LF 文本行，而不是零字节文件；后者在原版编辑器中没有可编辑正文，按键只会发出禁止音。正常输入与 Done 回填已覆盖空账号、空密码、重复编辑和普通/全屏模式；只点 Done 不输入时仍保持空值。

**输入安全限制：**原版 PCE 不会遮掩密码，编辑时屏幕上会显示明文。由于它替换前台进程，卡上 `WEBSTATE.BIN` / `WEBEDIT.TXT` 在编辑期间也包含明文，返回后删除，但不属于安全擦除；异常退出可能留下临时文件。表单按钮会遮掩密码，GET 请求不会写入 `WEBURL.TXT`，交换机不记录查询参数。建议用独立测试账号，不要使用重要密码；HTTPS 只保护网关到网站，Simon 到网关仍是明文。

## 实体机与有线拨号

客户程序采用 8086 指令、NAV / DOS API，以及原机电话 BIOS 和内部 COM2 UART；没有修改原厂应用来实现 UI。RJ11 模式依据原厂软件的调制解调器路由、复位和 AT 拨号流程实现，**尚未在真实 Simon、电话配件或模拟电话线路上验证**。软件测试不能证明实体机兼容性。

配套主机网关可通过真实串口接自动应答调制解调器，在项目根目录运行：

```powershell
.\amps-switch\SimonWeber_Modem_Server.exe --serial COM4 --baud 2400 --answer
```

将 `COM4` 改为主机调制解调器的串口。`--answer` 初始化 Hayes 调制解调器并启用来电自动应答，不会主动拨出电话。连接路线为：

```text
Simon + 兼容电话线/调制解调器配件
  → 电话线路或供电的模拟线路设备
  → 应答调制解调器 → 主机串口 → SimonWeber 网关
```

两台模拟调制解调器通常不能只用无源电话线直连；线路设备需提供相应供电和振铃。实体使用时，将卡中 `WEBNUM.TXT` 改为真实应答端号码或线路设备拨号码；Auto 应依据原厂配件 ID 选择有线线路，也可在 Connect 中强制选 RJ11，实际识别仍待真机验证。`5551003` 仅是虚拟交换机服务号。详细握手、流控和网关限制见 [SimonWeber-Gateway.txt](../../amps-switch/SimonWeber-Gateway.txt)。

## 编译

需要 NASM、Python 3，以及项目中的 `cards/smts/make_smts_card.py` 公共 MZ、资源和 CardTrick/FAT12 卡格式工具；不需要把 SMTS 程序装入浏览器卡。现有脚本使用项目内 `msys64/usr/bin/nasm.exe` 和 `msys64/ucrt64/bin/python.exe`。

从项目根目录执行，生成新卡以保留正在使用的卡：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\cards\simonweber\build_card.ps1 -OutputPath simonweber-test-1800k.bin
```

默认输出名为 `simonweber-1800k.bin`。可通过 `-Url`、`-Number` 指定初始地址和拨号号码，`-Mode auto`、`-Mode amps` 或 `-Mode rj11` 指定初始连接模式（默认 `auto`）。Connect 的选择保存在卡中 `WEBMODE.TXT`（`0` 为 AMPS，`1` 为 RJ11，`2` 为 Auto），进入原生地址编辑器再返回也会保留。仅在确实要覆盖旧卡时加 `-Force`，覆盖会丢失卡内修改。交换机及串口网关用 `amps-switch/build_switch.ps1` 单独编译。

## 验证范围

模拟器实测已通过 AMPS 首次加载、连续页面加载、有线模式及实际 HTTPS 示例网站访问；这不代表支持任意网站。原生顶部进度条、普通/全屏切换、两档字号重排，以及 Auto 模式在两次传输之间插拔 RJ11 配件后按 AMPS → RJ11 → AMPS 路线加载也有回归测试。真实 Simon、配件和电话线路尚未测试。

原生 UI 的接口与已验证操作记录见 [NAV_UI_NOTES.md](NAV_UI_NOTES.md)；电话 BIOS 路由依据记录在 `weber_rf.inc` 注释中。
