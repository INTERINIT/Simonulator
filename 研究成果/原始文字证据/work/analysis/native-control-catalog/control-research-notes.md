# 原始研究文字：control-research-notes.txt

来源路径：`work/analysis/native-control-catalog/control-research-notes.txt`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

IBM Simon / Navigator 原版控件研究笔记
2026-10-10；只读研究，没有修改原厂程序、项目源码、卡镜像或 guest 内存

范围与证据等级
================
“已证实”指原厂截图、同帧内存记录、原厂指令之间能相互对应。
“实现线索”表示找到原厂结构或服务，但尚未完成独立第三方调用验证。
不要将“视觉上像现代控件”误写成 Windows 风格独立 widget class。
Navigator 的界面主要是统一对象记录 + ROM 图元/背景 + 应用事件代码。

1. 原生入口和共用记录（已证实）
================================
INT 99h 是 resident Navigator 服务；应用初始化传 BX=segment、CX=36字节请求块offset。
原厂例证：work/analysis/system-diag-runtime.asm，物理 5B4AA..5B53F。
服务 01h 设置客户端，请求块 current context 用 21h，29h 设置消息头/对象表。
显示整页用 02h；单对象更新用 03h，参数 request+4=object ID。
原厂单对象包装函数 5B43:011A = 5B54A..5B559，AX=3、INT99。
原厂整页包装函数 5B43:0110 = 5B540..5B549，AX=2、INT99。
0Ch 是事件调度器；各应用拿返回 ID 执行自身逻辑。

重要纠错：旧 cards/smts/NAVIGATOR_API.md 将 12h 称为“注册”不准确。
本轮 native_ui 同伴核对 NAV load-image 6A3F..6A63 -> 7D6F：12h 按 ID 找对象，
返回它在表中的索引/句柄，而不是动态注册一个新对象。实际对象来自 29h 的表。
此笔记未修改旧项目文档，避免超出此次只读任务。

单个对象 34 bytes（17个little-endian word），本轮确认字段：
 +00 ID
 +02 flags（可见/可交互/高亮等位，未把全部位命名）
 +04,+06,+08,+0A 原生几何坐标与尺寸
 +0C,+0E 文字 far pointer
 +10 font ID
 +12,+14 文字位置偏移
 +16 行距
 +18 ROM .icn ID（0060h 是不额外画固定图元的常用值）
 +1A,+1C 图元位置偏移
 +1E,+20 外部 bitmap far pointer（也供结束记录指向背景串）
注意：以上 +10/+18 等是十六进制byte偏移，不是word索引。
记录中的命中区尺寸与固定图元尺寸并不相同。

NAV renderer 具体地址由 native_ui 同伴提供：load-image 5FFD..64E5。
底层文字服务13h在B52E..B590把9个word交给D6C9；原厂包装在5B75F..5B7A9。
14h/15h/16h/17h/19h/1Ah包装见5B81C..5B8CA，但复杂文字/列表状态结构还没完整验证。

2. 选择框：空框/勾选/互斥（已证实）
=====================================
外观：原版是大方框打勾，不是小圆点radio。
原厂 Button Test 用同一视觉类型实现 Yes/No 互斥；互斥由应用自己保证。

最强代码证据：work/analysis/system-diag-runtime.asm，5A30A..5A4FD。
 - 5A315 设置消息记录5，5A31C/5A321提供消息头762C与对象表0EF8。
 - DIAGSMSG.@US record5 的文本正是 Button Test / Up / Down / Yes / No。
 - 5A3F9..5A409 根据事件0069h（Yes）、006Ah（No）分支。
 - 5A41F 把 DS:1064 改为0042h；5A439把DS:1086改为0041h。
 - 5A45C/5A476是反向选择。
 - 每次改状态前后用03h对象刷新服务，ID仍是69h/6Ah。
 - 5A4CE以DS:1064==42h判断Yes结果，而不是检测一个神秘系统radio属性。

对应内存：work/analysis/system-diag-memory.bin，DS=6AA8h。
 表物理6B978；Yes对象6BACC，No对象6BAEE。
 Yes记录：0069 0028 0157 00B3 001D 001F 0000 0000 0002 0003 FFFD 000D 0042 FFF7 FFFC 0000 0000
 No 记录：006A 0028 0186 00B3 001D 001F 0000 0000 0002 0003 FFFD 000D 0041 FFF7 FFFC 0000 0000
 0041h=空框，0042h=勾选框。0043/0044的具体禁用/按下语义本笔记不自行推断。
 ROM .icn 41..44图元头表示40x40px，而上述布局/命中区是29x31，不要混淆。

Filer 第二重证据（本轮抓取、只用触摸）：
 native-control-catalog/capture-extra/filer-system-memory-1m.bin，System表72DCC。
   System Memory框72E98的图元42h；Card Memory框72EBA图元41h。
 native-control-catalog/capture-extra/filer-card-memory-1m.bin，Card表731AC。
   System Memory框73278的图元41h；Card Memory框7329A图元42h。
 标签与方框是两个对象；System文字ID66h，Card文字ID67h。

3. Filer 文件夹标签（已证实是复合页，不是单个圆角Tab控件）
============================================================
本轮Filer table的 Notes / Address Book / Fax / Calendar / Mail / To Do / Sketches
均为普通文字+命中区对象，.icn=0060h；文件夹轮廓不在这些对象记录里。
视觉轮廓来自对象表前40byte背景条带（每byte指定一条16px高的ROM背景图）。

System表前背景bytes（物理72DA4..72DCB）：
24 24 22 01 02 02 02 02 02 04 08 0A 0C 09 0B 0D 09 0B 0D 09 0B 0D 02 02 02 02 02 02 02 02 02 02 02 02 04 25 25 1E 1F 20
Card表前背景bytes（物理73184..731AB）：
24 24 22 01 02 02 02 02 02 04 08 0A 0C 09 0B 0D 09 0B 0D 09 0B 0D 02 02 02 02 02 02 02 02 02 03 25 25 25 25 25 1E 1F 20
这里08/0A/0C和09/0B/0D组合作为首行/后续文件夹条带。

System Notes对象72F20：
0068 0228 00A2 00B3 0024 004A 0BD2 788C 0002 0004 FFFB 000F 0060 0000 0000 0000 0000
System Address Book对象72F42：
0069 0228 00A2 005B 0024 0047 0BD8 788C 0002 0004 FFFB 000F 0060 0000 0000 0000 0000
Card对应地址73300、73322，结构相同。
其余依次每34bytes，ID68h..6Eh覆盖7个名称。
文字资源：原厂FILERMSG.@US record1/2，包含System/Card Memory及各文件夹名称。

两页内存使用条是flags=0002、shape60的无文字对象：System730FC、Card73542。
这里只确认其记录/外观；尚未单独逆向容量条填充比例的app计算函数。

4. 标题、日期时间和 Dock（已证实）
==================================
标准四Dock对象ID0Ah/0Bh/0Ch/0Dh分别Help/Phone/Mobile Office/Back。
普通页面的Dock外观由原版背景/图元绘制，文字消息对应位置为-1。
ID0Eh是title/time区域的标准记录；标题字符串来自应用资源，日期时间不由SMTS/
SimonWeber重新画。应用仅提供对象/消息，NAV原生显示与刷新。
Filer Card标题对象73234，标题far ptr788C:0BB2，内容“Filer”。
标准Dock几何：纵向原生坐标0258h（600）；横向00C5、0093、0061、002F。
注意原生坐标200x640在MAME显示实现中旋转映射，勿当普通桌面x/y。

导航语义由客户端事件逻辑接上：0Bh/0Ch不能只绘出图标即自动启动Phone/Office。
第三方程序已验证用22h切换 C:\PHONE.EXE 或 C:\PHONE.EXE 1；Back回父页也需处理。
22h是Navigator EXE app switcher，不是普通DOS EXEC（会强制检查EXE类型）。
原有代码及已验证接口见cards/smts/NAVIGATOR_API.md、cards/simonweber/NAV_UI_NOTES.md。

5. 帮助、模态提示、滚动按钮（原厂路径已证实）
==============================================
原厂共用消息窗口包装：system-diag-runtime.asm 5B8ED..5B943（5B43:04BD）。
它把参数放到36byte请求块，SS:局部34byte workspace写到request+0E/+10，
然后AX=2Ah INT99创建/设置消息页，AX=20h INT99运行消息页，最后取返回选择。
Button Test 的Dock Help事件0Ah在5A488..5A49E调用这个共用包装，
传mode4和帮助记录27h，而非应用自行写像素或绘制一个额外help按钮。
这与SMTS使用2Ah+20h显示About/Coming Soon的路径一致。

原版Password帮助截图native-calculator-help.png展示：
 - 盖住正文的圆角框；原页面标题和Dock变为背景状态
 - 多段可滚动文字
 - 下翻/上翻小箭头按钮（禁用箭头有网点）
 - 消息窗口自己的返回箭头
静态警告图system-diag-7600.png展示同系对话框的大OK按钮、?、Back。
“对话框自己的帮助/返回”与“主页面标准Dock”是两种布局，不能简单等同。
本笔记未独立验证2Ah所有mode参数的行为全集，也不声称滚动列表ABI已完成。

6. 列表、文字编辑与边界（避免过度结论）
======================================
已知原厂屏幕经常用多条普通对象+上下箭头实现列表/菜单，而非独立现代ListBox。
PHONE常驻表native-select-app-memory.bin中的72F18/73562有一组8行宽按钮与
图元12h/14h箭头，但仅凭未激活常驻表不应标注为某个具体“Last 10”页面。
复杂可编辑文字服务14h/17h/19h存在，其linked-node状态格式未全部验证。
可可靠复用的编辑路径是原厂PCE.EXE（Simon原版键盘、Done Dock）：
 C:\PCE.EXE <card text file> <title with underscores> /M240
原厂SELECT使用同一命令形式；SimonWeber已测试原生Done返回；不是修改PCE。
相关证据cards/simonweber/NAV_UI_NOTES.md；frame-7400.png为原版PCE键盘。

7. 可供参考大图使用的原版截图（已目视核对）
==========================================
路径以下除注明外相对D:\MAMESIMON\work\analysis。

新鲜同帧截图（capture-extra，供root优先采用）：
 native-control-catalog/capture-extra/filer-system-memory.png
 native-control-catalog/capture-extra/filer-card-memory.png
 同名.bgrx是原LCD640x200像素（显示方向另由合成步骤处理），同名-1m.bin可核对结构。
 native-control-catalog/capture-extra/mobile-office.png
 native-control-catalog/capture-extra/system.png
 native-control-catalog/capture-extra/time-settings.png
 native-control-catalog/capture-extra/calculator.png

已有历史原厂截图（非SMTS/Weber自制UI）：
 pcmcia-reopen-present.png       Filer，已插卡，选择框/文件夹/容量条/四按钮/Dock
 pcmcia-mobile-present.png       Mobile Office，图标栅格与Card Apps
 diag-nav-3900.png               System Settings，四选一勾选框和OK
 system-diag-10400.png           Display Test结果：Yes/No选择与OK/Help/Back
 system-diag-7600.png            失败提示对话框：多行正文与宽OK
 native-calculator.png          实际是Password页面，不是Calculator！含可用/虚线禁用按钮
 native-calculator-help.png     实际是Password帮助，滚动帮助页，不是Calculator Help！
 simonweber-ui/frame-7400.png    原版PCE文字编辑器/键盘（外层启动者是Weber，但控件来自原PCE）

8. 文件来源与复核命令
=====================
原厂消息资源基准目录：
 D:\MAMESIMON\work\analysis\smts-dump-copy-c-20261003-115532\extracted\DUMP\C
DIAGSMSG.@US record5 文件offset04D9..05D2；FILERMSG record1 offset0184..026C、
record2 offset026C..0370。消息资源是dword header/offset table+正文，不是裸字符串数组。

本轮只读解析脚本：native-control-catalog/inspect_original.py。
示例：python inspect_original.py capture-extra/filer-card-memory-1m.bin
旧片段capture必须加base：python inspect_original.py ../native-select-app-memory.bin --base 0x50000
消息：python inspect_original.py <FILERMSG.@US> --messages
扫描只匹配标准Dock开头，无法枚举所有无Dock或改变Dock位置的对话框；
例如Button Test要直接读取6B978，不能把“扫描没找到”当作“没有控件”。
