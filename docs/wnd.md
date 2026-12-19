# wnd：公共窗口接口

React 应用开启 `ELATE_ENABLE_REACT` 后链接 `Elate::elt`，包含 `<elt/wnd.hpp>`。
`elt::wnd` 是同一个 `elt::ui::wnd`，不是另一层窗口对象：

```cpp
auto wnd = elt::wnd::create(bundle);
namespace ev = elt::ui::event::wnd;

auto closing = wnd.on<ev::close_req>([&](const auto&) {
    if (can_close()) wnd.close();
});
auto closed = wnd.on<ev::closed>([](const auto&) { /* 窗口已关闭 */ });

wnd.show();
return elt::run(wnd);
```

C++ 直接用 `elt::ui::wnd wnd;` 创建隐藏窗口，默认自绘、客户区为 640×480 逻辑单位。
用 `wnd.set_title("Elate")` 设置标题，用 `wnd.title()` 读取，不需要构造一个配置对象。
`wnd.scale()` 是设备 DPI 比例；`wnd.ui_scale()` 是应用内容缩放比例，默认 `1`，可用
`wnd.set_ui_scale()` 设置为 `0.5`–`3`。标准 React 场景的最终绘制比例是两者相乘。
如需原生标题栏，在创建时显式传入 `wnd_decor::system`。

`create(bundle)` 执行受信任的 JS、读取 JSX `<Window>` 的标题、装饰模式及可选初始宽高（默认 640×480 逻辑单位）并创建隐藏窗口；
窗口持有 QuickJS 与控件场景的绑定。窗口打开后 `<Window>` 仍可动态更新 `title`（同步更新原生与自绘标题栏），但装饰模式与初始尺寸仅在创建时生效。
`show()` 不启动事件循环；`elt::run(wnd)`
借用主窗口，在实际关闭后返回。没有全局注册，不支持多窗口会话。
窗口事件定义于 `<elt/ui/event/wnd.hpp>`。保留 `on<T>()` 的返回值才能持续接收，
销毁订阅即退订。每个窗口独立派发。输入仍由库路由到控件；事件订阅不替换这个过程。
`event::wnd::key` 不承载字符或 IME 文本。

原生嵌入同样链接 `Elate::elt`，用低层 `wnd(decor, hooks, client_sz)` 和
`runtime::run_desktop(wnd, hooks)` 自行提供内容及调度；无需 React 时可在构建时关闭 `ELATE_ENABLE_REACT`。

- **窗口请求不是窗口状态。** `req_maximize()` 返回 true 表示已请求，不表示已最大化。
  窗口管理器的通知更新 `state()`；能力变化也发 `event::wnd::state_changed`，让 UI 重新读取
  `caps()`。不支持的操作返回 false；i3 不映射成全屏或 scratchpad。
- **关闭分两步。** 系统关闭按钮和 `req_close()` 都产生 `event::wnd::close_req`，不自动关闭。
  没有 `close_req` 订阅时默认接受（注册 `closed`、`key` 等不影响默认关闭）。
  有订阅时至少一个处理器要显式调用 `close()` 才关；请求的订阅全部执行后才实际关闭，
  然后发一次 `closed`。建议只有一个处理器负责关闭决策。低层旧 `wnd_hooks._on_event`
  仍接管关闭策略。显式销毁对象时清理资源但不回调。关闭后不再发送其他事件，
  除查询最后一次状态外，不再操作窗口；重复 `close()` 不报错。
- **事件统一坐标。** 鼠标位置和客户区大小用客户区逻辑单位，左上为原点。
  物理像素换算在后端。尺寸和缩放一起更新后再派发 `event::wnd::metrics_changed`。
  已投递到客户区的鼠标按下有对应的释放或取消，即使指针拖到了窗口外。
  Win32 按窗口 DPI 换算；X11 从根窗口 `RESOURCE_MANAGER` 的 `Xft.dpi` 读取当前桌面比例，
  资源变化时重新计算逻辑客户区并派发同一事件。X11 没有统一的每窗口 DPI 协议，因此这里采用
  桌面级比例，未设置 `Xft.dpi` 时回退到 96 DPI（比例 1）。
- **自绘只归 UI。** 自绘模式的命中回调只返回客户区、拖动或缩放区。
  标题栏上的可点击按钮返回 `client`，由 UI 处理，不把一次按下同时交给 UI 和系统拖动。
  默认自绘，系统标题栏可在创建时显式选择；不支持在运行时切换。
- **调度和绘制独立。** 不向应用暴露 `HWND`、X11 `Window` 或绘图上下文。
  原生窗口与绘制表面的连接属于后端内部；事件泵、QuickJS 定时器、IME、触摸和多窗口
  调度均不放进本接口。回调在 UI 线程上执行，不把异常抛过平台消息入口。
  命中回调应立即返回，不执行脚本或等待。不要在回调里销毁 `wnd` C++ 对象，
  应使用 `close()`；在绘制记录回调期间会延迟到回调结束，并丢弃待提交帧。
  `set_title()` 同步更新原生标题与标准自绘标题，低层自绘内容可读取 `title()`。
- **运行入口。** 调用 `show()` 后，用 `elt::run(wnd)` 驱动事件和已绑定的任务。
  低层绘制回调接收用于记录命令的 `gfx::painter&` 和客户区像素范围。
  Win32 与 X11 都在原生事件批次、到期任务之后准备并提交新帧。多次内容失效合并；
  内容没变时，原生重绘请求复用上一帧命令，不再进入应用布局或绘制回调。
  Win32 保留 `WM_PAINT` 的 GDI 呈现；原生调整大小循环暂未回到 Runtime 时，
  先回放上一帧，剪裁到当前客户区，新布局由 Runtime 随后提交。X11 使用 Xlib 呈现。

### DPI 接入约定

DPI 相关能力分成三层，不能把它们合并成一个缩放值：

1. **设备感知**：平台后端知道当前窗口所在设备的 DPI。Win32 使用每窗口 DPI 感知和
   `WM_DPICHANGED`；X11 使用桌面级 `Xft.dpi`。这一层决定 `wnd::scale()`。
2. **DPI 缩放**：把逻辑坐标转换成当前设备的物理像素，或把输入物理坐标转换回逻辑坐标。
   这一层由 runtime、平台后端和 `gfx::scaled_painter` 完成。
3. **界面缩放**：应用或用户偏好的内容缩放，通过 `wnd::ui_scale()` 和
   `wnd::set_ui_scale()` 设置，默认是 `1`，范围是 `0.5`–`3`。标准 React 场景把它与设备
   DPI 相乘；它不改变原生窗口的逻辑客户区尺寸，只改变内容布局、字体、绘制和命中。

应用只使用逻辑坐标。`wnd::client_sz()`、`event::wnd::ptr::_pos` 和
`event::wnd::wheel::_pos` 都是以 96 DPI 为基准的逻辑像素；`wnd::scale()` 返回
“物理像素 / 逻辑像素”的当前比例。布局、命中和绘制必须使用同一个值：

```cpp
const float scale = window.effective_scale();  // window.scale() * window.ui_scale()
const auto physical_pos = window.to_physical(ptr_event._pos);
const auto ui_pos = window.to_ui(ptr_event._pos);
elt::gfx::scaled_painter painter(target, scale);
```

后端的职责分成四步：

1. 创建窗口时取得初始比例，并把逻辑客户区换算成物理客户区；
2. 收到平台 DPI 或桌面资源变化时，先更新比例和物理表面，再更新逻辑客户区；
3. 输入从物理坐标转换成逻辑坐标后才投递给 UI；
4. 渲染把逻辑绘制命令转换成物理坐标，字体也按同一比例测量和栅格化。

Win32 使用线程级 `DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2`、`WM_DPICHANGED` 的建议矩形
和 `GetDpiForWindow`。X11 使用 `Xft.dpi`，监听根窗口的 `RESOURCE_MANAGER` 属性变化；桌面 DPI
变化时物理窗口保持不变，因此逻辑客户区尺寸会按新比例重新计算。Xft 不可用时，核心字体按
物理字号缓存加载；找不到对应字号时才回退到 `fixed`。比例或客户区任一发生变化，后端都必须
只派发一次 `metrics_changed`，并请求一帧新的布局和绘制。

实现验收：一份计数器代码在 Win32/X11 启动、点 +1、调整大小和关闭；
上层无平台分支、不处理原生消息。自绘模式验证标题不叠加；不支持的按钮不出现；
拒绝第一次关闭请求后窗口保持可用，接受第二次请求后只收到一次关闭通知。

C++ 命名：类型/函数/文件用 snake_case，数据成员用 `_name`。
允许 `wnd`、`sz`、`req`、`opts` 这类清晰简写；保留 `client_sz` 而不是 `clnt_sz`。
React 不改名，继续使用 `<Window>` 和 camelCase 属性。

### 用户主动发起的屏幕取色

`wnd::can_pick_screen_color()` 只查询后端是否具备取色能力，不抓取输入或读取像素。焦点或抓取冲突仍可能让随后由用户发起的取色失败。Viewer 在 XWayland 等不支持整屏取色的环境中不显示吸管，其他颜色编辑操作不受影响。

原生 UI 可在按钮释放或键盘激活后调用 `wnd::pick_screen_color()`。不能取得本次输入时返回
`false`；成功启动后等待一个 `event::wnd::screen_pick`。左键点击只取该位置的一个屏幕 RGB
像素（0xRRGGBB），不会保存屏幕图像。Esc、右键、失焦或 `cancel_screen_pick()` 取消且不返回
颜色；平台读色失败报 `unavailable`。调用者应在窗口销毁时丢弃未完成状态。能力不发布到被预览
的 JavaScript。当前支持 Win32 普通交互桌面和原生 X11 TrueColor；不支持 Wayland/XWayland
全桌面或受保护内容。物理采样坐标不经过预览 DPI 或逻辑单位转换。

需要区分重叠的编辑会话时，把自己的非零标识传给 `pick_screen_color(request)`；完成事件的 `_request` 对应原来成功启动的请求，失败的重复启动不会覆盖它。
