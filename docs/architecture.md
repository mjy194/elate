# 目录与边界

`elt::app` 使用一条 UI 循环调度多个顶层窗口，窗口构造时自动登记，运行期间可创建和关闭，见 [窗口用法](wnd.md)。
C++ 内嵌窗口在父表面裁剪合成，共用顶层窗口的输入和任务调度。后续归属和停靠设计见 [App、Window 与 View：职责和生命周期](app-window-view.md)。

| 目录 | 职责 |
| --- | --- |
| `include/elt` | 公共 C++ 头文件 |
| `include/elt/core/{geom,color}.hpp` | 共享几何与 RGBA 颜色值类型，不引入 Core 链接依赖 |
| `src/core` | 控件树、节点身份、属性和事件，不依赖 JS |
| `include/elt/core/ctrl` | 树节点控件协议（事件、脏标记与子节点挂载能力），不依赖 Gfx 或 UI 布局 |
| `include/elt/ui/ctrl/ctrl.hpp` | 视觉控件基类 `ui::ctrl`（样式、测量、排列、绘制和输入意图） |
| `src/ui/{ctrl,layout,style}` | 具体控件、布局、样式绘制 |
| `src/gfx` | 绘制接口及命令描述 |
| `src/render` | 绘制执行、设备、表面和呈现，含渲染相关的平台适配 |
| `src/runtime` | UI 线程循环、任务调度、原生窗口宿主、QuickJS 接入 |
| `src/runtime/{win32,x11}` | 私有原生窗口、等待和收取系统事件、窗口消息与 DPI |
| `3rdparty/quickjs` | QuickJS 上游源码 |
| `packages/react` | React 自定义 renderer 与绑定类型 |
| `tools/eltviewer` | 原生 React 预览和 Elements 审查工具 |
| `tests/fixtures/react` | Counter JSX、bundle 构建和 React 回归 |

Core 可以独立于脚本构建。节点以仅限当前树使用的 ID 标识，移动时 ID 不变；删除子树会使所有相关 ID 失效。点击测试直接调用控件场景的同步事件入口，不包含系统鼠标输入。可选的 React 适配层将修改提交到同一棵树，不执行绘制，也不需要另一棵原生控件树。

无窗口测试直接驱动 QuickJS 宿主；Win32 和 X11 的 Counter 使用同一个
`run_uiloop()`。Runtime 每轮先处理有限数量的原生事件，再执行已到期的
QuickJS 任务，并处理待提交的一帧。没有工作时，通过平台 pump 等待系统消息、
唤醒信号或任务截止时间。Core 不接触平台 pump；Render 不驱动事件循环。两端的 `uiloop.cpp` 后端只实现等待、消息泵和唤醒。控件树、输入分发、QuickJS、布局及渲染共享同一 UI 线程。后台工作只投递数据，由 UI 线程消费。

Win32 的多个 HWND 共用线程消息队列。`src/runtime/win32/` 管窗口生命周期、DPI 和消息循环，
通过回调交付消息；`src/render/win32/` 只管 GDI 缓冲及呈现。
Linux 目前每个窗口保留独立的 X11 连接，`src/runtime/x11/` 轮转处理活跃连接，一次等待所有连接和共享唤醒源，
`src/render/x11/` 管 Xlib 绘制和双缓冲呈现。不依赖 Wayland 原生协议，
可由桌面上的 XWayland 提供 X11。两端的原生窗口适配与渲染后端都不依赖控件树、
React、QuickJS 或示例。

React 应用共用 `elt::wnd::create(bundle)` → `show()` → `elt::run(wnd)`。
Viewer 使用同一个 `elt::runtime::react_host` 类型、控件场景与原生渲染后端，审查面板由工具自行绘制。
新版预览默认审查 React 已提交的组件树；Renderer 在 Inspector 模式下发布快照，原生节点 ID 只用于位置、绘制和属性编辑。
预览及命中通过同一个独立 DPI 坐标转换，工具栏继续使用系统 DPI。
`runtime/wnd_scene` 把窗口输入、DPI、标题栏和布局绘制接到控件场景，
启用 React 时，`react_host` 通过 `src/runtime/js/` 下的私有 `elt::js` 层接入 QuickJS；
开启 `ELATE_BUILD_COMPILER` 时，编译器同样通过该私有封装层执行只编译校验，而不引入 React 宿主或 UI 运行时文件。
库不依赖 Viewer 或测试夹具。QuickJS 继续按 C 编译；C API 只在 `src/runtime/js/` 私有封装里使用，
控件树、计时器调度和 React 提交逻辑留在宿主。

`js::value` 独占一个引擎引用，只能移动；`js::value_view` 只用于短期借用。
计时器和事件回调用 `dup()` 保留引用；向 JS 对象设置属性时移交引用，由封装处理失败路径。
不同 context 的值不能混用。销毁顺序是订阅和回调值、context、runtime，
最后释放终结器的待回收句柄；关闭时不运行排队的 JS 任务。
旧头文件 `<elt/runtime/qjs_host.hpp>` 保留源码兼容别名，已有二进制需重新链接。
源码仍按职责分层，构建时合编为一个 `libelt`，不产生模块静态库。
原生自测和平台驱动位于 `tests/desktop/`。

## 渲染头文件

控件只依赖公共的 `<elt/gfx/painter.hpp>`。GDI、X11 的具体 Painter 声明随实现放在 `src/render` 内部，仅供后端与 Runtime 使用，不透出原生句柄。

## 基础几何

公共几何类型定义在 `<elt/core/geom.hpp>`，只依赖标准库。Gfx、Render 和平台后端可以包含此头文件，不需要链接控件树或事件实现。
布局与绘制记录使用整数客户区像素（`elt::pt`、`elt::sz`、`elt::rect`）；
窗口尺寸、指针事件及标题栏命中回调仍使用浮点逻辑坐标（`elt::ptf`、`elt::szf`）。
逻辑坐标以 96 DPI 为基准，DPI 换算只在宿主、平台窗口和 `gfx::scaled_painter` 边界执行。
Win32 使用每窗口 DPI；X11 使用桌面级 `Xft.dpi`，两端都通过 `metrics_changed` 通知比例或
逻辑客户区的变化。应用界面缩放属于 UI 场景状态，通过 `wnd::ui_scale()` 与设备比例相乘，
不写入 `display_list`，也不改变原生窗口的逻辑客户区尺寸。
矩形采用左上包含、右下不包含，布局裁剪和命中使用同一套定义。

## 控件与布局（已接通）

- `core::ctrl` 只定义树节点协议（类型化事件、脏修订通知与 `accepts_children()`），不依赖 `gfx` 或 `ui::layout`；
  `ui::ctrl` 派生自 `core::ctrl`，定义共同的样式、测量、排列、绘制和输入意图接口。`uitree` 的节点以 `shared_ptr<core::ctrl>` 持有控件。
  移动不重建控件；删除先撤销树归属和控件事件，正在执行的回调可以持有临时强引用，退出后才析构。具体控件由 UI 工厂创建，场景通过 `ui::as_ui_ctrl()` 安全识别视觉控件。
- `ui/layout` 定义布局约束与子项接口；`column` 决定子控件的可用尺寸和位置。
  `btn` 只测量期望大小，服从布局的最终矩形，不知道父容器的类型。
  `ctrl_scene` 生成用于绘制与命中的同一份布局结果。`hit_test(pos)` 返回最上层的几何命中，包含文字和禁用控件。
  每个交互场景配一个 `ui::input_router`，借用场景并保存焦点、悬停和指针捕获状态。
  `hit_target(pos)` 按绘制逆序跳过不接收指针、已移除或被禁用的节点，并检查祖先是否可用。
  每次 `scene.layout(...)` 后调用 `input.reconcile()` 清理失效焦点和按压，再用 `scene.paint(painter, input.visuals())` 绘制。
  Style 属性通过 C++ `prop_desc` 校验并应用；`ui::ctrl_style::impact_to()` 根据最终解析后的样式变化
  决定 paint/layout 脏标记，避免 CSS 属性的静态 descriptor impact 与 border-box 等动态布局效应不一致。
  C++ UI Style 层由 `<elt/ui/style/css_value.hpp>`、`<elt/ui/style/stylesheet.hpp>` 与
  `<elt/ui/style/style_engine.hpp>` 组成：`style_engine` 持有已加载的多个 stylesheet（按加载顺序合并、
  同名 filename 替换）、节点级 `className` / inline / JSX layout 声明以及 Inspector 掩码与间距覆盖，
  负责 class 匹配、`:root` 变量展开、source-order cascade 和来源 trace 生成。React adapter 通过
  `loadStyleSheet(source, filename)` 与 `host.applyStyle(...)` 提交声明，不再在 JS 侧执行运行时样式计算或保存
  样式状态；样式切换通过加载另一份 CSS 覆盖变量或规则完成，不引入独立 theme API。
- `btn` 自己处理按下、移出、释放和取消。宿主将 `pointer()` 或 `key()` 的结果交给 `input_router::dispatch()`，
  在控件方法返回后派发 `click` 和 `value_change`。派发期间持有控件强引用，允许回调删除节点。Win32/X11 将原生键归一为
  `event::wnd::key`，`input_router` 按已布局的可见顺序遍历焦点，
  只把普通按键送给当前焦点控件。按钮的鼠标、Enter 和 Space 共用同一个
  `core::event::ctrl::click`。文本输入、IME 和通用快捷键尚未接入。
- React 的 `<button>` 创建 `btn`，`<column padding={20} gap={8}>` 创建列容器。
  普通 `<view>` 仍可用，是零间距的列容器。不接 HTML、CSS 或原生系统按钮。

## 类型化事件

控件实例与应用广播范围共用 Core 的类型化订阅机制，各自拥有
订阅生命周期。Runtime 可把后台投递的事件排到 UI 线程派发，
不把自定义事件放进窗口事件的 `variant`。见 [事件与生命周期](event.md)。

## React 与 JS API

`packages/react/react_adapter.js` 把 React 的结构与属性更新交给原生桥接。私有桥接不作为应用 API。
QuickJS 宿主在 bundle 求值前安装 `setTimeout`、`clearTimeout`、`performance.now()`，
`uiloop` 根据到期时间运行任务以及 Promise 队列。公开的 `elt.window.configure(title, decorations)`
不依赖 React，设置单窗口的创建选项；不公开系统 timer 句柄。

## 窗口装饰与绘制边界

参考 SDL 的做法，窗口后端负责原生窗口、事件与非客户区命中；
绘制后端只消费 `gfx::painter` 原语，不持有 React 或控件树。
GDI 和 Xlib 现在共用计数器的绘制逻辑，而不是各写一份控件绘制。
两端字体实现暂不统一，X11 的核心字体目前只用于 ASCII 示例。

React 的单窗口入口通过 `<Window title="..." decorations="system|custom|none">`
设置创建选项，默认自绘。系统模式交给窗口管理器；自绘模式由 `ui::frame` 画
标题栏和按钮，命中返回拖动、缩放或客户区；无装饰模式不画标题栏。
窗口创建后暂不支持切换这些属性；不限制未来扩展成多窗口。
Win32 通过原生命中测试驱动拖动和缩放；X11 通过窗口管理器协议请求操作，
并按窗口允许的动作决定显示哪些按钮。WM 可以拒绝请求，例如 i3 平铺窗口
不会像浮动窗口那样响应拖动。Windows 11 的 Snap 菜单不在这版范围内。

参考：[SDL 窗口命中接口](https://wiki.libsdl.org/SDL3/SDL_SetWindowHitTest)、
[Win32 窗口实现](https://github.com/libsdl-org/SDL/blob/main/src/video/windows/SDL_windowswindow.c)、
[X11 窗口实现](https://github.com/libsdl-org/SDL/blob/main/src/video/x11/SDL_x11window.c)。
未引入 SDL 依赖。Wayland 原生后端暂不实现。

## 公共窗口接口

见 [wnd 接口与验收边界](wnd.md)。平台无关的纯窗口值类型（`wnd_mode`、`wnd_state`、`wnd_decor`、`wnd_hit`、`wnd_caps`、`wnd_hooks`）定义于 `<elt/ui/wnd_types.hpp>`，供 `ui::frame` 等 UI 组件在不引入 Runtime 头文件的情况下使用；与 Runtime 绑定的窗口宿主 `elt::wnd`（保留 `elt::ui::wnd` 兼容）与 `elt::run` 声明在顶层门面头文件 `<elt/wnd.hpp>` 中，与 `<elt/app.hpp>` 并列。`elt::wnd` 暴露窗口生命周期、状态、能力和带逻辑坐标的
事件；`elt::app` 统一驱动窗口和帧准备，`runtime::run_desktop()` 保留为单窗口兼容入口。Windows 的同步非客户区查询留在窗口过程。

## 帧准备与呈现

- 两端共用 Runtime 帧阶段：收取原生事件 → 执行到期任务 → 处理内容失效、
  执行应用绘制回调并记录一份 `gfx::display_list` → 提交给原生后端。
  尺寸或比例变更会准备新帧；内容没有变时，原生重绘只重放已提交的命令。
- 命令列表由 gfx 定义，Runtime 保留每窗一份已提交的帧，并不为每个控件保存像素。
  Win32 的 `WM_PAINT` 只回放 GDI，不运行布局或 JavaScript；X11 的 Expose
  也只重放。React 提交期间不根据半更新的树准备新帧；提交结束才恢复录制。Render 不收取输入，也不持有 UI 状态。

## Core 原型类图（现状）

[Graphviz 源文件](core-class-diagram.dot)。生成预览：
`dot -Tsvg docs/core-class-diagram.dot -o core-class-diagram.svg`。

这张图对应当前 `include/elt/core/uitree.hpp`。
`uitree` 拥有内部节点记录；父子关系通过 `node_id` 表达，`read()` 返回快照。
每个节点都持有一个实际控件及可选的 `type_id`（对应 `type_registry` 中的类型名）；父控件的 `accepts_children()` 决定能否挂子节点，Core 不枚举具体 UI 控件种类。移动保留 ID，删除子树会让相关 ID 失效。
`ctrl::on<T>()` 订阅控件事件；场景只有确认控件仍挂载、且祖先均启用时才派发点击。
宿主向 React 提供不透明的 `weak_ptr<ctrl>` 句柄，JS 不延长控件寿命，也不传数字 ID。
未提交的候选子树由 QuickJS 终结通知在宿主安全边界回收。
目前没有通用事件路由、独立布局树或样式引擎。布局、绘制和按钮命中已迁到 UI 库；
`wnd` 接在 Runtime，仍独立于 Core。

## Core 目标类图（设计基线）

[图源](core-target-class-diagram.dot)，基于 12 月 1 日的
[《轻量跨平台 UI 库设计文档 v0.1》](https://chatgpt.com/c/6b0e6b16-439c-83ee-a382-ec1b44d1f123?messageId=1ad67d4f-6ff0-54c8-b44b-c4a5fd814833)
第 3、4 节及接口附录。按后续决定，首版用 React 接入，不画 XML Tree Loader。
图中接口是设计草案，使用当前 snake_case 命名，不代表已实现或已定签名。

- 后续若引入 `uictx`，它只组织 UI 上下文和更新协调。`uitree` 持有控件，包括创建后未挂载的控件；
  移动保留身份，删除解除树归属。树内 ID 不跨 React 桥接，React 持有控件的弱句柄。
- `type_registry` 按类型共享属性描述；节点用具体字段存常用值。清除本地属性后，由 `ui/style` 决定生效值。Core 只收集变更影响并合并更新，批次不是回滚事务。
- Core 提供类型化事件和派发基础。命中、焦点和捕获需要在接入层明确分工，不为它们提前引入通用管理器；销毁时清理节点关联。布局与样式算法属于 UI，窗口、绘制后端、JS 运行时都不进入 Core 的依赖。

Runtime 还提供 `react_scene_adapter` 和 `react_panel`。前者通过 `react_host::input()` 路由输入，
在语义事件派发后处理到期的 JS 任务，后者封装工具面板所需的 Host、消息、布局、滚动和命中桥接。Viewer
仍然拥有 Elements、Styles 和预览的业务模型；被审查应用与 Viewer 面板使用独立的 React Host，
避免把 Inspector 能力暴露给应用 bundle。
