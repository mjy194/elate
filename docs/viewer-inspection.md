# Elements 与 JSX 来源

Elements 显示已提交的 React 组件和实际原生控件，点击预览选中元素，或用 Ctrl+F 按组件名、属性、文本搜索。
点击节点树底部的 `↗ 文件:行:列` 或在选中节点后按 Ctrl+Enter，会在 Elements 内打开**该节点的 JSX 调用处**
（不是组件函数的定义处）。行、列从 1 开始；同名节点按各自 JSX 调用处定位。同一 JSX 调用反复生成的多个实例
可有相同源码位置，但仍是不同的 React 节点。源码面板是只读的：上下/翻页键或滚轮上下浏览，左右键横向移动，
Esc/返回回到原树和选择。没有源码数据时显示“无 JSX 源码位置”，不会按名字猜。

```sh
# 安装可选开发包后可直接用 eltviewer path/to/App.jsx；保存会自动重建
node tools/eltviewer/bundle.mjs path/to/App.jsx preview.js
# 包含入口目录之外、同一项目内的 JSX/TSX，请显式指定项目根
node tools/eltviewer/bundle.mjs src/pages/App.jsx preview.js --source-root ./src
# 打包时不包含项目源码快照
node tools/eltviewer/bundle.mjs src/App.jsx release.js --no-sources
```

默认只有上述 **Viewer 开发打包器** 嵌入快照。普通生产打包不需要源码，发布前不要把含有项目源码的预览 Bundle 当发行包。
项目根默认为入口文件的目录；外部文件（包含符号链接越界）、node_modules、隐藏目录以及超限文件不嵌入。
单文件最多 256 KiB；Viewer 最多接收 128 个文件、4 MiB 的快照。仅记录有编译器源码位置且能与已提交 props 身份对应的 JSX。
没有元数据的旧 Bundle、动态 createElement、某些 clone/合成节点与原生回退树仍可审查，但没有源码跳转。
Viewer 展示的是**本次打开的 Bundle 内的原文**，不从磁盘猜测文件，也不根据 Bundle 字符串启动编辑器或 shell。

## 样式、盒模型和工具边界

- 标题栏、Elements、Styles、Computed 使用内置的 JSX 组件树；宽窗 / 窄窗切换不重建这些工具根。当前每个大面板有自己的持久 React/QuickJS Host（Styles 与 Computed 共用一个），打开颜色面板时才额外创建取色组件的 Host。被检查的应用与它们隔离，没有 Viewer 的消息通道、桌面取色或文件操作能力。
- 同一原生节点可以叠加多个类规则、JSX 内联样式和显式 JSX 布局属性；面板显示实际来源，点属性名可查看原值、解析值和状态。点数值调试产生更高优先级的本地覆盖。取消勾选保留本次声明，可勾回；× 在**这个元素的预览**中删除该层，不动其他实例或磁盘。重置恢复该元素当前主题和 JSX 的值，不盲目恢复旧颜色。旧 bundle 没有来源数据时只显示能读到的原生最终值。
- 不把变更回写 JSX。选中组件只有一个最外层原生节点时才显示单盒；多个不相交的宿主不会拼成虚假的内容盒。margin、border、padding、content 四层都取自同次原生布局。四边按上、右、下、左显示实际占用的 dp，父布局分给子项但未使用的空白不算 margin。Computed 的物理像素和预览 DPI 另列。
- 内边距和外边距支持 1–4 个非负整数（0–32767，单位可省略或写 px、dp），以及四个方向的长属性。支持 CSS 类、JSX style、整条或单边长度使用主题变量；原来的容器 JSX padding 属性仍优先。负 margin、auto、百分比和相邻 margin 合并不在此子集内。原生第三方控件未指定样式 padding 时继续沿用虚函数 padding()；显式 0 也会覆盖，移除样式后恢复原生行为。声明启停按该声明覆盖的边独立重算；临时编辑一条长属性只覆盖该边，其他边继续随主题变化，勾选、删除或重置后按最新声明重算，不改源码。
- 屏幕吸色由平台返回启动时的请求标识；切换节点、重载 bundle 或关闭颜色编辑后，过期结果不得写入新对象。普通颜色输入不需要屏幕取色能力。
