# 原始研究文字：REFERENCE_GUIDE.txt

来源路径：`work/analysis/native-control-catalog/REFERENCE_GUIDE.txt`

> 本节按原记录保留，可能包含早期方案或已失效的本地路径；当前状态以专题汇总和源码为准。

IBM Simon 原生控件参考图
=======================

reference/simon-native-controls.png 是完整大图；A1～C4为样本编号，D组为上下文页面。
编号仅用于沟通外观选择，不是系统API编号。

A：未修改的原版 Phone / Time 页面，含真实按下态
B：未修改的 Filer / Calculator / Sound Settings / PCE / Help 等页面
C：独立测试程序通过原厂 NAV 的34字节对象记录调用ROM图元，不冒充原版app实景
D：原版整页，便于比较控件与页面背景、标题、Dock之间的关系

素材仅无损裁剪、旋转至正常屏幕方向、最近邻整数倍放大；没有重绘按钮或修改纹理。
大部分源图来自MAME screen:pixels()的实际LCD输出，不带鼠标/触摸光标叠加。
每个样本的来源文件、裁剪坐标和实际像素尺寸均在reference/manifest.json。

已核实的实现方式
----------------
1. 原版应用向驻留NAV提交34字节对象记录，文字、图元、字体、命中区分别指定。
2. 背景是表前40条16像素高的条带。Filer文件夹页签轮廓来自背景组合，
   并非一枚可任意拉伸的“Tab按钮”。
3. 选择框ICN41h为空，42h打勾。Button Test的Yes/No等互斥选项由应用事件代码
   同时更新两枚选择框，再调用03h重绘；尚未证实存在独立radio控件类型。
4. 原生Help/消息框采用INT99h的2Ah加载资源、20h显示流程；内部有自己的返回键，
   弹窗期间背景Dock不可操作，并不等于Dock失效。
5. 12h实际按ID查找对象索引，修正了早期“注册控件”的说法。
6. 图元尺寸不等于命中区尺寸。例如0Bh图元80×48，对应70×39命中区；
   2Dh图元96×48，不能直接套进54像素宽的按钮格。
7. C4虽然有网点纹理，仍能触摸并反相，所以不能据外观断定其“禁用”状态。
   网点图元与原版页面背景的完整合成关系还需继续验证。

重要边界
--------
这不是所有系统控件的穷举，也不把各app自己实现的行为假定为通用NAV类。
当前参考图中没有伪造的“通用禁用按钮”。模态背景灰化是实际截图，可见D4。
本次未替换正式浏览器卡镜像。浏览器源码中的按钮外观仍处于暂停的实验状态，
需待选型后再整理、回归和打包。

可复核资料
----------
control-research-notes.txt：非按钮控件、原始指令和内存证据
../simonweber-ui/NATIVE_CONTROL_CATALOG.md：按钮试绘、按下/松开状态和图元尺寸
capture-extra/capture-index.txt：原版页面导航路径和无光标LCD捕获说明
capture_phone.lua / run_capture_phone.py：Phone/Sound/Help实际触摸捕获
build_catalog.py：大图与分组参考表生成器
