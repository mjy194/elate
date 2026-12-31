# Elate 项目约定

适用范围：整个 Elate 仓库的一方代码。设计边界见 [docs/architecture.md](docs/architecture.md)，窗口行为契约见 [docs/wnd.md](docs/wnd.md)。文档里标为原型或草案的代码不是新接口的命名样板。

## 命名

- 项目名写 `Elate`，仓库与项目目录写 `elate`。C++ 根命名空间统一用 `elt`；公共头文件放 `include/elt/`，以 `<elt/...>` 引用。
- C++ 的类型、函数、枚举值、局部变量和自有源文件名用 `snake_case`。类和结构体的数据成员用前置下划线 `_name`，例如 `_width`、`_client_sz`；不用 `width_` 或 `m_width`。
- 命名空间已经表达归属，类型名不要再加项目或模块前缀。新接口采用 `elt::ui::wnd`、`elt::core::uictx`、`elt::gfx::painter` 这类写法；不再新增 `ewnd`、`el_wnd`、`ui_ctx`、`elt::graphics` 等并行拼法。这里的示例是目标命名，不代表接口已实现。
- 简写只用约定清楚的词，例如 `wnd`、`sz`、`req`、`opts`、`gfx`。用 `client_sz()`，不用 `clnt_sz()`；`req_close()` 表示发起关闭请求，`close()` 表示确认后实际关闭，不要仅为统一拼写而合并语义。
- React/JS 不套 C++ 规则：组件用 `PascalCase`（如 `<Window>`），属性、事件和函数用 `camelCase`（如 `onClick`）。现有 CMake target、外部 API 和第三方源码不因本规范机械改名。
- 新代码按本规范写；碰到旧名，不要照着扩散。迁移已有公共接口时，同步改声明、实现、调用方、测试和文档，不在无关改动里做全库重命名。

## 格式

- `if`、`else if`、`else` 的分支语句另起一行并缩进。单语句分支可以省略花括号，但不写成 `if (cond) return value;`。 换行规则由 `.clang-format` 控制；`.clang-tidy` 不要求给单语句分支补花括号。

## 分层和目录

- `include/elt/core/{geom,color}.hpp`：公共值类型 `elt::pt`、`elt::sz`、`elt::ptf`、`elt::szf`、`elt::rect` 和 `elt::color`（及 `elt::gfx::color` 别名）。只依赖标准库；使用它们不需要链接 Core。
- `src/core`：保留式控件树、节点身份和生命周期、属性变更、类型化事件派发。不依赖操作系统消息泵、渲染后端、Gfx、UI 布局或 QuickJS。`uitree` 与 `node_id` 直接放在 `core`，是控件树的基础结构；事件范围由控件持有，树不提供点击接口；树节点协议 `core::ctrl` 留在 `include/elt/core/ctrl`，视觉控件基类 `ui::ctrl`（`include/elt/ui/ctrl/ctrl.hpp`）及按钮等具体控件归 `ui/ctrl`。
- `src/ui`：控件行为、布局、样式和自绘标题栏。窗口的公共能力与平台无关；默认自绘，React 可在创建时选择系统标题栏。控件只描述怎么画，不为每个控件分配画布 或保存一份像素。
- `src/gfx` 定义 `painter` 等绘制接口和命令；`src/render` 执行绘制，管理渲染设备、表面、缓冲和呈现。Render 不读取控件树、不算 UI 布局、不收输入，也不驱动事件循环。Win32 的 `BeginPaint/EndPaint` 属于 GDI 绘制事务，与消息泵分开。 GDI/X11 的头文件就近放在 `src/render/{win32,x11}`，不通过 `include/elt` 暴露平台类型。
- `src/runtime` 的 `uiloop` 是唯一 UI 循环；树、事件、JS、布局、渲染同线程。通用调度在 `src/runtime/uiloop.cpp`，平台等待、取消息和唤醒在 `src/runtime/{win32,x11}/uiloop.cpp`，不保留 runner 层。原生窗口和同步消息仍由平台窗口实现处理。不新建顶层 `src/window` 或 `src/platform` 来装这些实现。
- Win32/X11 后端对上交付同一套窗口事件和逻辑坐标。应用和普通示例不直接处理 `HWND`、`WM_*` 或 `XEvent`；专门的后端测试除外。`WM_NCHITTEST` 等必须同步答复的查询由后端读取已提交的窗口状态或命中区域，不进异步队列，也不调用 JS。布局、重绘失效和准备新帧走共用逻辑；实际呈现保留平台各自的方式。
- V1 只做 Win32 和 X11；不添加 Wayland 或 SDL 依赖。第三方 QuickJS 放 `3rdparty/quickjs`，宿主接入放 `src/runtime`，React 适配放 `packages/react/react_adapter.js`，桥接只传指向实际控件的弱句柄；公共 JS API 使用 `elt`，标准计时器由宿主安装。React 是 V1 唯一的声明式入口，不引入 XML、HTML、DOM 或 WebView；C++ Core 仍可独立构建。

## 验证

- 命名检查统一配置在 `.clang-tidy`，`.clangd` 在编辑器里显示同一套检查。需要把命名违规变成构建错误时，配置 CMake 时加 `-DELATE_STRICT_NAMING=ON`（兼容 LLVM 18+，配置阶段会运行 `clang-tidy --verify-config` 校验 `.clang-tidy`；如需指定特定版本，可通过 `-DELATE_CLANG_TIDY=...` 覆盖）。
- 本地复现 CI 检查（与 `.github/workflows/ci.yml` 保持一致）：
  - `packages/react/` 独立 JavaScript 单元测试（零依赖，直接加载内置 `3rdparty/react-runtime/`，无需 `npm ci`；安装 `node` 时 CTest 也会作为 `elate.react.unit` 运行）：
    ```sh
    npm --prefix packages/react test
    ```
  - Linux X11 严格测试模式（推荐用于完整验证与 CI，要求全部测试依赖齐备，缺失任意依赖在配置阶段直接以 `FATAL_ERROR` 失败；需 `ninja-build`、`pkg-config`、`libx11-dev`、`libx11-xcb-dev`、`libxft-dev`、`libxtst-dev`、`libxi-dev`、`xvfb`、`xauth` 和 `node`）：
    ```sh
    cmake -S . -B build -G Ninja -DBUILD_TESTING=ON -DELATE_REQUIRE_ALL_TESTS=ON
    cmake --build build
    ctest --test-dir build --output-on-failure
    ```
  - Linux X11 默认（宽松）测试模式（`ELATE_REQUIRE_ALL_TESTS=OFF`，适用于未安装全部可选 X11/Node 工具的本地环境；配置阶段会输出 `WARNING` 摘要列出所有被省略的测试及其缺失依赖）：
    ```sh
    cmake -S . -B build -G Ninja -DBUILD_TESTING=ON
    cmake --build build
    ctest --test-dir build --output-on-failure
    # 仅运行全部 X11 桌面测试（含 counter_backend/counter/counter_system/counter_none/multi_window/screen_pick/viewer_open/draw_text）：
    ctest --test-dir build -R "^elate\.x11\." --output-on-failure
    ```
  - Windows Win32 构建与 CTest（在 MSVC Developer Command Prompt / PowerShell 中，需 `ninja` 和 `node`）：
    ```sh
    cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DBUILD_TESTING=ON
    cmake --build build
    ctest --test-dir build --output-on-failure
    # 仅运行全部 Win32 桌面测试（含 counter_backend/counter/counter_system/counter_none/multi_window/screen_pick/viewer_open/callback_error）：
    ctest --test-dir build -R "^elate\.win32\." --output-on-failure
    ```
  - 严格命名检查（Linux X11，安装 `clang-tidy` 18+ 及上述 X11 开发包与 `xvfb`）：
    ```sh
    cmake -S . -B build-strict -G Ninja -DBUILD_TESTING=ON -DELATE_STRICT_NAMING=ON
    cmake --build build-strict
    ```
  - Linux 非默认特性开关矩阵（与 `.github/workflows/ci.yml` 中的 `linux-feature-matrix` 保持一致，均开启 `-DBUILD_TESTING=ON -DELATE_WARNINGS_AS_ERRORS=ON`）：
    ```sh
    # core-only（纯 C++ Core，仅需 ninja-build）：
    cmake -S . -B build-core-only -G Ninja -DBUILD_TESTING=ON -DELATE_WARNINGS_AS_ERRORS=ON \
      -DELATE_BUILD_VIEWER=OFF -DELATE_ENABLE_REACT=OFF -DELATE_BUILD_COMPILER=OFF -DELATE_ENABLE_X11=OFF
    cmake --build build-core-only && ctest --test-dir build-core-only --output-on-failure

    # no-react-compiler（无 React 宿主，验证编译器与 X11 draw_text）：
    cmake -S . -B build-no-react-compiler -G Ninja -DBUILD_TESTING=ON -DELATE_WARNINGS_AS_ERRORS=ON \
      -DELATE_BUILD_VIEWER=OFF -DELATE_ENABLE_REACT=OFF -DELATE_BUILD_COMPILER=ON -DELATE_ENABLE_X11=ON
    cmake --build build-no-react-compiler && ctest --test-dir build-no-react-compiler --output-on-failure

    # no-xft（禁用 Xft，验证 X11 核心字体 fixed 回退分支）：
    cmake -S . -B build-no-xft -G Ninja -DBUILD_TESTING=ON -DELATE_WARNINGS_AS_ERRORS=ON \
      -DELATE_ENABLE_XFT=OFF
    cmake --build build-no-xft && ctest --test-dir build-no-xft --output-on-failure

    # no-x11（无桌面后端，验证 React 宿主与编译器）：
    cmake -S . -B build-no-x11 -G Ninja -DBUILD_TESTING=ON -DELATE_WARNINGS_AS_ERRORS=ON \
      -DELATE_BUILD_VIEWER=OFF -DELATE_ENABLE_REACT=ON -DELATE_ENABLE_X11=OFF
    cmake --build build-no-x11 && ctest --test-dir build-no-x11 --output-on-failure
    ```

- 涉及窗口、事件或绘制边界时，验收标准是同一份 Counter 上层代码在 Win32/X11 能打开窗口、点击加一、调整大小和关闭。关闭测试应能拒绝第一次请求、接受第二次，并只收到一次关闭通知。
- 区分无窗口测试、交叉编译和真实 GUI 验证。只做文档变更时不用重编；不要把 README 的描述、公共头文件的声明或测试通过当成某个尚未接入接口的实现证明。
