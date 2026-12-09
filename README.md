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

`eltviewer` 是原生窗口，只打开你信任的本地 JSX 源文件或 JS bundle。它用 Elate 的真实控件树和渲染后端，不是浏览器或 WebView。
Win32 和 X11 构建默认生成 Viewer 和 `libelt`。测试默认不编译，所以从干净的源码目录构建工具不依赖 Node/npm：

```sh
cmake -S . -B build-viewer
cmake --build build-viewer
```

打开已打包的 `.js` 不需要 Node、npm 或源码构建工具。要直接打开 `.jsx`，先给 Elate 源码目录安装锁定的开发依赖：

```sh
npm --prefix packages/react ci --ignore-scripts
./build-viewer/tools/eltviewer/eltviewer path/to/app.jsx
```

也可以用 **Ctrl+O** 选择文件。Viewer 用本地 esbuild 在后台持续增量构建，保存入口或依赖后自动更新；编译、运行或挂载失败会保留上次成功的预览。不会执行项目自带的构建脚本，不需要服务器，也不保留 React Hooks 状态。Node.js 18+ 通过 PATH 或绝对路径 `ELATE_VIEWER_NODE` 查找；二进制脱离构建时的源码目录使用时，把 `ELATE_VIEWER_DEV_ROOT` 指向可信的 Elate checkout。两项设置都只影响 JSX。

要生成无需开发工具的独立 bundle，可用：

```sh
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

**颜色面板。** `ColorPicker` 是可复用的 JSX 组件，用项目打包器即可导入：

```jsx
import { ColorPicker } from 'elate/react/color-picker';

<ColorPicker initialColor="#2468AC"
  onPreview={showDraft} onCommit={saveColor} onCancel={discardDraft} />
```

不传 `requestSample` 时不展示吸管；若宿主获得授权，可以注入 `() => Promise<string | null>`（RGB 字符串，取消返回 null，不可用则 reject）。组件不读取桌面或当前应用的私有状态，也不替换应用的主题。通过格式菜单在 HEX、RGB、HSL 之间切换；透明度独立于色相。组件向宿主报告标准十六进制颜色，用最后两位表示非不透明的 Alpha。键盘事件只沿当前聚焦控件的祖先分发；`onKeyDown(event)` 返回 `true` 会阻止默认按键行为，不等同于文本输入/IME。

Viewer 中点 Styles 的**色块**打开面板，点旁边的数值仍可直接编辑。也可用 **Ctrl+Shift+K** 打开所选元素的首个颜色。取色器位于样式声明之后、Box Model 之前。拖动二维色域、色相或透明度，或选择 3×8 色板，即时预览。输入有效颜色后按 Enter 或点面板外确认，Esc 撤销本次会话；高度不够时可滚动 Styles 区。**屏幕吸色**仅在用户激活后读取下一次选中的一个像素；Esc 或右键取消吸管。Win32 / 原生 X11 支持，XWayland 不提供跨桌面采样。工具 UI 与被检查的应用使用不同的 React/QuickJS 实例，普通 bundle 不获得桌面权限。内置面板无需 Node 即可运行；改动 JSX 后用 `node tools/eltviewer/ui/build.mjs` 刷新源代码发行包中的预编译产物。

**主题 CSS。** Viewer 打包器把 `.css` 导入为字符串；应用通过 `setStyleSheet(css)` 注册样式，再用 `className` 和 `setTheme(name)`。支持单类选择器、`:root` 和 `[data-theme="…"]` 变量块、`var()` 和按声明顺序覆盖；同名 JSX 内联样式优先。Inspector 可为实际原生节点添加或临时覆盖已支持的样式属性。切换主题会刷新原声明的值，但保留当前临时覆盖；可单项或全部还原到最新声明。没有 CSS 继承、浏览器 DOM、动画或整节点透明度合成。

独立的智能家居核对页放在 `tests/fixtures/react/smart-home.jsx`，与 `smart-home.css` 一起打包。居家与离家模式切换 CSS 变量，保留控件节点和 Slider 状态。

- **F12** 显示或隐藏右侧审查区。宽窗口并排显示 React Elements 和详情，窄窗口改为上下拆分；拖动分隔线可调整宽度。**Ctrl+F** 按组件名过滤，保留匹配项的祖先。树支持折叠、滚轮和方向键。已有 bundle 可继续预览；要看到 React 组件树，需用新版 adapter 重新打包，否则会标明是原生控件树。
- **Ctrl+Shift+C** 进入拾取模式，悬停看边界和尺寸，点选定位到 React 树而不执行应用点击；退出拾取后画布可正常交互。组合组件的边界是其首层原生后代的包围矩形。**Computed** 查看实际尺寸、盒模型、对应的原生节点和整次布局耗时。
- **Styles** 按样式表规则（文件、行、选择器）、JSX 内联/布局属性和 Inspector 覆盖显示真实声明。点属性名可展开原表达式和解析结果；取消逐行勾选会回落到下一层，× 只在当前实例的预览中移除该声明，重置恢复最新来源。点数值或颜色可建立临时覆盖，数字用 Enter 提交、Esc 取消。查看[来源、编辑范围与实测盒模型](docs/viewer-inspection.md)。
- 顶栏分别控制逻辑画布宽度 **390 / 540 / 720 dp / Fit** 和预览 DPI **1×–3×**，默认是 390 dp / 96 DPI。画布高度取自 React 的 `Window`。改宽度会重新布局；改 DPI 会改变实际绘制和命中映射，不改变所选逻辑宽度和工具栏 DPI。中键拖动可移动超出视口的画布。
- **Ctrl+O** 或文件夹按钮打开受信任的 JavaScript bundle。Linux 文件选择器需要 zenity 或 kdialog；未安装时可以通过命令行传入路径。
- **F5 / Ctrl+R** 或重载按钮重新读取 JS bundle，或强制重建 JSX；成功后替换当前 React 会话，失败保留最后一次成功的预览。重载不保留 Hooks 状态。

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
