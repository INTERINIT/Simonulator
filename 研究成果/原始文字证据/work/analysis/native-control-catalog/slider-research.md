# 原始研究文字：slider-research.txt

来源路径：`work/analysis/native-control-catalog/slider-research.txt`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

Sound Settings B3 原生音量滑杆：已逆向的原厂组合方式
2026-10-10

证据文件
--------
capture-extra/filer-card-memory-1m.bin：本轮原版 SELECT 驻留内存，DS=6CF3h，
代码从51840h开始。虽采集时前台是Filer，SELECT的Sound代码和静态表仍在。
capture-phone-clean/phone-rings-objects.txt：滑杆可见时同帧对象表。
capture-phone-clean/phone-rings.lcd.png：名字是phone-rings，实际为Sound Settings。
原厂SYSMSG.@US记录5为Sound Settings，记录6明确说明拖动Volume slider。
资源路径见control-research-notes.txt第8节。

不是系统中一个未公开的“Slider class”
----------------------------------
原版SELECT直接组合以下原生服务；因此同样组合它们符合原厂控件路径：
 - .icn 000Eh：ROM提供的窄圆头滑块图元
 - INT99/06h：两条平行1px线形成轨道
 - INT99/11h：持续取得按压、坐标和普通控件ID
 - INT99/03h：以对象ID重新绘制旧/新滑块
应用自己把位置映射成音量0..32，然后更新BIOS音量状态。
浏览器只复用UI部分，绝不调用设置硬件音量、蜂鸣器或GPIO函数。

原厂对象
--------
Sound页表6DB14h（DS:0BE4h），thumb对象6DC02h（ID67h）。
静态记录17 words：
0067 0008 0071 0073 001D 001F 0000 0000 0002 0003 FFFD 000D 000E FFFC 0002 0000 0000
滑杆显示时位置变为00A2h，见phone-rings-objects.txt。
 +04=纵向top113，+06=反向横坐标，+08/+0A=29x31命中/布局区。
 +18=000Eh原版图元，+1A=-4，+1C=+2。
flags0008h意味着它不是普通click-and-release按钮；SELECT另处理整个轨道命中。

原码流程（本节地址均为上述1MiB snapshot物理地址）
------------------------------------------------
5955A开始Sound页面函数，59560设置SYSMSG记录5，59576提供DS:0BE4表。
59582查询对象67h，返回索引乘34，读取对象+04为滑杆top存DS:806C。
5959A通过原生02h整页绘制，595AA调用59984画轨道，595B4调用59A4C设置滑块。

59984..59A4B track绘制：
 对Sound分支，在long=top+14和top+15各画一条，short=180到20。
 5AA4:0156包装在5AB96..5ABB7，将4个参数复制到request+4/+6/+8/+0A，
 然后AX=6 INT99。不是自己在LCD framebuffer画线。

59A4C..59B24初始化thumb：
 59AED查询67h；把当前音量乘-148、除32，再加180，写对象+06。
 移动前后调用5AA4:010E（AX=3 INT99），保持原生图元绘制/擦除方式。

5983C..59873输入循环：
 调5AA4:02C2 = 5AD02..5AD43；该wrapper用AX=11 INT99。
 请求块基址DS:84AB，输出：
 +04 / DS:84AF -> DS:8474：native长轴坐标（页面竖向0..639）
 +06 / DS:84B1 -> DS:8472：native反向短轴坐标（0..199，越小越靠显示右侧）
 +08 / DS:84B3 -> DS:8476：按压状态，0=松开
 +0A / DS:84B5 -> AX：控件/事件ID
 原wrapper将输入+08设0；若调用者传1000才用1000特殊值。
 此服务是原生输入调度，不是用于网络等待的通用yield。
 按住时记事件ID、调用59B25拖动逻辑；松开时执行最后按下控件ID。

59B25..59CFB拖动逻辑：
 横坐标在28..175，纵坐标在top..top+29且按压时处理。
 59C67..59C97对Volume将反向横坐标转换到0..32并记要更新的ID67h。
 59CA2擦旧图元；59CDF将short+5写thumb+06；59CE4重新画图元。
 59CEA..59CF3保留上次坐标以避免重复绘制。

SimonWeber复用接口
-----------------
cards/simonweber/weber_slider.inc（CPU8086，近函数，CS=DS）：
 - weber_slider_sync(AX=0/1)：写web_zoom并把thumb定位到180/32；不绘制。
 - weber_slider_redraw：用于全屏整页，先临时用shape60绘制干净背景，再原生
   06h轨道、03h ROM0Eh thumb。避免已经绘制thumb后又被03h反相擦除。
 - weber_slider_draw：只用于没有绘过thumb的干净页面。
 - weber_slider_dispatch：以原厂11h循环接收输入，普通按钮按下记ID松开返回；
   捕获轨道拖动，改变thumb位置；松手且档位变化返回70h。
 - weber_slider_reset：页面/菜单切换时清理尚未完成的拖动/按键ID。
宿主提供nav_serv、web_service、web_zoom、web_slider_object，全部在本app自己的段。
UI helper top547 -> track561/562，与原版相对几何一致。

浏览器只有两档真实ROM字体1/3。位置越右越大，阈值反向short106；
不声称有连续字号，更不把原版音量0..32假装成32档页面缩放。
与原版的有意区别：轨道被拖动捕获后允许手指移出轨道区域，仍钳制两端；
这样是触摸容错，不是更改NAV或触屏硬件。

验证状态
--------
test_slider.py + slider_test.asm：实际组装并运行8086机器码，Unicorn只mock
INT99边界。10项覆盖两方向、拖动、无变化、阈值、普通Dock、超值钳制和绘制顺序。
该单元测试不等于真机/NAV集成通过。UI合并后仍应在真实guest中验证拖动、
直接点轨道、Back/Exit/Dock，以及字体重排后滑杆位置与web_zoom一致。

附：Filer B6 原生容量条（2026-10-10补充）
--------------------------------------
同一filer-card-memory-1m.bin中的物理73542是ID79h、flags0002h的边框。
flags0002h并非填充：NAV load-image6285的(flags&17h)进入CD3Eh；
D181..D2B1只XOR矩形边缘。flags1是加厚边，flags4是间断/纹样边。

真正的容量填充在原厂SELECT物理6C220..6C266：
 先调用5AA4:012E（物理5AB6E），参数：
   long=509-(Card页?40:0), short=170, height=10, span=139, mode=2。
 再同一包装，span=(usedPercent*139/100)，mode=4。
 此包装在request+4/+6/+8/+0A/+0C写五个参数，AX=5 INT99。
 它不是更改对象宽度，也不是每次重绘边框。

NAV服务05h路由5DEF->6671..66C8->D2EF：
 request+04=长轴top，+06=反向短轴right，+08=长轴height，
 +0A=短轴span（内部加1，实际绘span+1列），+0C=mode。
 底层D518..D550确认mode1=AND清位，mode2=OR置位，mode4=XOR，mode8=点纹。
 原Filer先mode2重置整个内部，再mode4画当前已用量，正好避免XOR旧图残留。
 浏览器可照此调用原生服务，不应把flags2误当成实心条。
 零进度应跳过第二个绘制调用，span=0仍会画一列。
 地址均来自未修改的原厂代码；不要直接远调这些非固定的运行时地址，
 第三方程序使用INT99h公开分派入口。
