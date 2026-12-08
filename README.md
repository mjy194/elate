# Elate

轻量级原生 C++ GUI 库。V1 优先 Windows 自绘，计划用 QuickJS 接入 React。不使用 XML、浏览器 DOM 或 SDL3。

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build -C Debug --output-on-failure
```

CMake 对外只提供 `Elate::elt`，每个构建目录只生成一种库。
默认静态（Linux 上是 `libelt.a`），设置 `-DBUILD_SHARED_LIBS=ON` 改为动态
（Linux 上是 `libelt.so`，Windows 上是 DLL 及工具链需要的导入库）。
Core、UI、Gfx、Runtime 和可选后端不再各自产出静态库。开启 React 时，
QuickJS 编入同一个库，不单独发布。
无窗口 C++ 测试共用一个 `elt_tests` 可执行文件，CTest 仍逐项运行；
例如可直接运行 `elt_tests elate.core.uitree`。Counter 示例单独构建。

当前已有独立于 JS 的 C++ 控件树和无窗口计数器测试。可选的 React 适配支持无窗口测试，以及 Win32 和 Linux X11 自绘计数器。见 [目录及边界](docs/architecture.md)。

## QuickJS + React 无窗口计数器

此构建入口在 Linux 云端验证。开发构建需要 Node/npm；生成的 bundle
在嵌入的 QuickJS 内运行，不需要 Node、浏览器或 React DOM。

```sh
npm --prefix packages/react ci --ignore-scripts
cmake -S . -B build-react -DELATE_ENABLE_REACT=ON
cmake --build build-react
ctest --test-dir build-react --output-on-failure
```

集成测试覆盖挂载、C++ 点击、Promise 微任务中的 `useState` 更新、
保留节点 ID 的重排及卸载。这条无窗口测试不依赖操作系统窗口。

## Windows x64 自绘计数器

同一套构建命令在 Windows 目标下会额外生成 `elate_counter_win32.exe`。
当前在 Linux 云端用 Zig 0.15.2（`x86_64-windows-gnu`）交叉构建验证。
该 EXE 内嵌 JS bundle，不需要 npm、Node 或旁边的 JS 文件。选择 Windows 动态库时，
默认在构建目录的 `bin/` 中生成 DLL 和示例程序。

在 Windows 10/11 桌面运行 EXE（若选择动态库，请确保 DLL 可加载），点击 +1，计数文本和按钮应该随每次
点击交替换位。按下后在按钮外松开不应计数。Windows CTest 的
`elate.win32.counter` 会打开窗口、发送鼠标消息并检查 GDI 绘制结果；
也可运行 EXE 并传入 `--self-test`，成功返回 0。GDI 是本阶段最小
验证后端，目前布局支持纵向排列，尚不包含生产级控件、主题或无障碍。

只构建库时可设置 `-DELATE_BUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF`。即使同时开启
`ELATE_ENABLE_REACT`，构建库也不需要 Node/npm。
Win32/X11 共用 `examples/counter/desktop_main.cpp`。应用链接 `Elate::elt`，
包含 `<elt/wnd.hpp>` 后只需创建、显示、运行：

```cpp
auto wnd = elt::wnd::create(bundle);
wnd.show();
return elt::run(wnd);
```

窗口事件用 `wnd.on<T>(handler)` 注册，返回的订阅在作用域结束时自动解除。
详见 [窗口接口](docs/wnd.md)。纯 C++ 同样链接 `Elate::elt`，可在构建时关闭 React。

## Linux x64 X11 自绘计数器

构建时需要 X11 开发文件（例如 Debian/Ubuntu 的 `libx11-dev`）。在上面的
React 构建命令基础上，运行：

```sh
./build-react/examples/counter/elate_counter_x11
```

需要桌面会话提供 X11 或 XWayland。可执行文件已经内嵌 JS，不用传脚本参数，
不需要 Node/npm。使用 Xlib 绘制并双缓冲呈现，计数器文本使用 X11 的基础字体，
不是通用文本渲染后端。不需要 SDL 或浏览器。旧的 `elate_counter` 构建目标
仍是无窗口测试；本发行包将 GUI 入口命名为 `linux-x64/elate_counter`。

在 X11 会话运行 GUI 程序带 `--self-test` 会检查窗口映射、释放在按钮外不计数、
点击加一、重绘、调整大小、拒绝第一次关闭和接受第二次关闭。安装 `xvfb-run` 与 `xauth` 后重新配置 CMake，
CTest 也可通过临时 X11 显示运行该自测。只需无窗口构建时可设置
`-DELATE_ENABLE_X11=OFF`。

### 标题栏模式

Windows 与 Linux 桌面计数器默认使用自绘标题栏，启动时无需传参。
应用可以在 React 中显式改用系统标题栏或关闭装饰：

```jsx
<Window title="Elate" decorations="system">
  <MainView />
</Window>
```

`custom` 用 Elate 默认标题栏，不需要额外声明 `TitleBar`。窗口后端仍负责系统动作。
在 i3 等窗口管理器，不能保证平铺窗可拖动、可最小化或可最大化；X11 只显示
窗口管理器对当前窗口声明允许的按钮，关闭始终可用。支持 `--self-test`
验证计数、重绘和自绘关闭。测试系统或无装饰分支时可分别追加 `--system` 或 `--none`。无窗口测试入口不变。
如果之前在 i3 配置里为本示例强制设置了 `border normal`，测试自绘时先禁用
那条规则，否则 i3 仍可能叠加一层系统标题。
## C++ public names

C++ APIs use namespace `elt` and include paths under `<elt/...>`,
for example `<elt/gfx/painter.hpp>`. The project name is Elate.

## C++ 命名检查

[项目命名规则](AGENTS.md)中的 C++ 大小写和数据成员前缀由
`readability-identifier-naming` 检查。`.clang-tidy` 保存规则，`.clangd`
在编辑器里启用它。配置时用 `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`，
并让编辑器的 clangd 指向实际的构建目录（例如启动参数
`--compile-commands-dir=build`）。Win32 和 X11 分别使用各自平台的编译数据库。

要把命名违规变成构建错误，安装 `clang-tidy` 后，在构建配置上加
`-DELATE_STRICT_NAMING=ON`。它检查当前配置实际编译的一方 C++，不会改源码。
命名检查不判断哪个模块该拥有接口，也不检查文件名或约定的具体缩写；
这些仍以 `AGENTS.md` 为准。
