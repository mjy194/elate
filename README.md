# Elate

轻量级原生 C++ GUI 库。V1 优先 Windows 自绘，计划用 QuickJS 接入 React。不使用 XML、浏览器 DOM 或 SDL3。

```sh
cmake -S . -B build
cmake --build build
```

CMake 对外只提供 `Elate::elt`，每个构建目录只生成一种库。
默认静态（Linux 上是 `libelt.a`），设置 `-DBUILD_SHARED_LIBS=ON` 改为动态
（Linux 上是 `libelt.so`，Windows 上是 DLL 及工具链需要的导入库）。
Core、UI、Gfx、Runtime 和可选后端不再各自产出静态库。开启 React 时，
QuickJS 编入同一个库，不单独发布。
无窗口 C++ 测试共用一个 `elt_tests` 可执行文件，CTest 仍逐项运行；
例如可直接运行 `elt_tests elate.core.uitree`。

当前已有独立于 JS 的 C++ 控件树和无窗口计数器测试。可选的 React 适配支持无窗口测试，以及 Win32 和 Linux X11 自绘计数器。见 [目录及边界](docs/architecture.md)。

## eltviewer：React 预览和元素审查

`eltviewer` 是原生窗口，只打开你信任的本地 JS bundle。它用 Elate 的真实控件树和渲染后端，不是浏览器或 WebView。
Win32 和 X11 构建默认生成 Viewer 和 `libelt`。测试默认不编译，所以从干净的源码目录构建工具不依赖 Node/npm：

```sh
cmake -S . -B build-viewer
cmake --build build-viewer
```

预览工具本身不需要 Node/npm。把自己的 JSX 编成 bundle 时才需要：

```sh
npm --prefix packages/react ci --ignore-scripts
node tools/eltviewer/bundle.mjs path/to/app.jsx app.js
./build-viewer/tools/eltviewer/eltviewer app.js
```

JSX 中可以从 `elate/react` 导入 `render` 和 `Window`。例如：

```jsx
import { render, Window } from 'elate/react';

render(<Window title="My UI">
  <column padding={24} gap={8}>
    <text>Hello Elate</text>
    <button>Run</button>
  </column>
</Window>);
```

原生布局和输入控件：

- `<row padding={8} gap={12}>` 横排子控件，按等宽轨道分配可用空间，不自动换行。
- `<grid columns={2} padding={8} gap={12}>` 使用等宽列，按每行子控件的最高值计算行高；最后一行保留列宽。省略 `columns` 默认 2。
- `<slider value={0.6} onChange={setValue} />` 的值是 0 到 1。拖动、方向键和 Home/End 都可调节；同一次拖动内的相同位置不会重复回调。传入 value 时 React 决定滑块位置，onChange 只报告操作提出的值；省略 value 时原生保留交互后的值。

- **F12** 显示或隐藏右侧 Elements；拖动分隔线调整面板宽度。点左上角选取图标，或按 **Ctrl+Shift+C**，悬停查看控件边界，单击定位到树节点。树支持折叠、滚轮和方向键；底部路径可跳转到父节点。
- **Styles** 点击属性值修改 `enabled`、`padding`、`gap`（后两项仅适用于列）；数字用 **Enter** 提交、**Esc** 取消。编辑立即作用于当前实例，不写回 JSX；React 以后也可以覆盖同一属性。
- **Computed** 查看实际位置、尺寸和盒模型（单位 dp）；**Layout** 查看列布局和间距。这里检查的是 Elate 原生控件，不是浏览器 DOM 或 CSS。
- **F5 / Reload** 重新读取 bundle，成功后替换当前 React 会话；加载失败保留上一次的预览。重载不是保留 Hooks 状态的热更新。
- Linux 需要 X11（或 XWayland）及 X11 开发文件。Windows 产物为 `eltviewer.exe`；动态构建时默认和 DLL 放在 `bin/`。

只构建库可设 `-DELATE_BUILD_VIEWER=OFF`；在新的构建目录中这也会默认关闭 React。
已有 CMake 缓存可同时指定 `-DELATE_ENABLE_REACT=OFF`。
Counter 不再是示例程序，只作为 `elt_tests` 中的 React 和桌面回归夹具。
用 `-DBUILD_TESTING=ON` 编译测试。启用 React 测试需要 Node/npm 并先运行上面的 `npm ci`；Linux 桌面测试需要 Xvfb。纯 C++ 应用仍可链接 `Elate::elt`，详见 [窗口接口](docs/wnd.md)。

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
