# eltviewer 的应用边界与样式约定

目标是让 eltviewer 使用 Elate 公开的 JS 能力实现工作台。`libelt` 是库，不依赖 eltviewer。`app`、`elt`、`os` 由框架提供，不新增 `viewer` 全局对象，也不把每个页面注册成 native 服务。

## 工作台样式（已接入）

[工作台外层](../tools/eltviewer/ui/chrome.jsx) 复用标题栏宿主，在统一的窗口逻辑坐标下布置缩放按钮、构建状态条和标题栏。宿主提交预览卡片边界、缩放值和构建状态；JS 选择按钮位置、计算缩放步进并处理点击，宿主校验后设置窗口 UI 缩放。该操作不修改预览设备的模拟 DPI。缩放命中使用已布局的按钮区域，不另存 C++ 命中矩形。

[工作台入口](../tools/eltviewer/ui/workbench.jsx) 在渲染之前先加载 [共享变量](../tools/eltviewer/ui/workbench.css)，再加载 [标题栏](../tools/eltviewer/ui/titlebar.css)、[元素树和源码](../tools/eltviewer/ui/elements.css)、[样式检查器](../tools/eltviewer/ui/inspector.css)。CSS 模块的默认导出是源码，`import` 只登记来源，`loadStyleSheet` 才将它交给当前宿主的样式引擎。各个面板宿主分别加载，不能给被预览应用注入这些样式。

- JSX 描述组件结构和绑定；JS 处理状态与交互，不根据状态计算色值或拼装字体、边框等样式对象。
- CSS 定义配色、字体、固定尺寸、间距和状态外观。使用 `:root` 变量与带组件前缀的单类选择器，状态类放在基础类之后。当前不依赖复合选择器或 `:hover` 等伪类。
- 例外是随运行数据变化的值：标题栏测量结果、滚动条位置、声明字段宽度、焦点框位置，以及色块展示的被检查属性值。固定轨道尺寸若参与 JS 测量，修改后需同时验证命中和布局。
- Styles 面板编辑的是**预览应用**的声明和临时覆盖，不是工作台主题。应用 CSS 和调试操作不得混为一套状态。

例如，元素行在选中与悬停同时出现时优先显示选中态：

```jsx
<stack className={row.sel ? 'tree-item tree-selected' : row.hot ? 'tree-item tree-hot' : 'tree-item'}>
  {children}
</stack>
```

构建依赖包含 JSX 和 CSS。更改工作台后，用 `elt build tools/eltviewer/ui/workbench.jsx -o tools/eltviewer/ui/workbench.js` 更新无宿主编译器时使用的离线包。`elate.viewer.workbench_css` 验证从源码生成的包，`elate.viewer.declaration_layout` 验证离线包。

## 嵌入式预览（已接入 C++，尚无 JSX 标签）

[runtime::react_view](../include/elt/runtime/react_view.hpp) 接收已求值的独立 `react_host`，不创建窗口、消息通道或第二个事件循环。Viewer 在候选宿主完成加载后调用 `mount()`，失败的候选不会替换当前场景。替换和 `clear()` 都会使旧宿主指针与布局引用失效。

- 外层 UI 循环合并 `next_task_delay()`，在安全点调用 `drain_ready_tasks()`。不要在 JS 回调里替换或销毁当前场景。
- `layout()` 以局部逻辑尺寸、渲染比例和布局修订号为缓存条件；同一比例下更换字体度量时应调用 `invalidate_layout()`。`frame()` 只借用当前布局。
- `paint()` 接受目标像素原点并裁剪到视口。设备边框、圆角、平移、模拟 DPI 和检查器高亮仍归 Viewer。输入先由外层换算到场景局部逻辑坐标，再由场景分发，捕获期间移出视口也要送达释放或取消。
- 宿主不继承工作台的权限。嵌入本身不提供不可信脚本沙箱；当前仍只加载受信任的入口。

## 能力归属（目标，不是已发布的 JS API）

| 场景 | 框架提供的能力 | 应用 JS 负责 |
| --- | --- | --- |
| 应用和窗口 | 启动上下文、窗口状态、缩放、关闭请求和通知 | 标题栏、快捷键和关闭策略 |
| 打开文件 | 文件选择与受控读取 | 过滤条件、取消和错误提示 |
| 预览 | 独立运行环境、编译加载、嵌入式渲染与输入路由 | 选择入口、重载、设备宽度和 DPI 预设 |
| 元素检查 | 已提交的检查树、命中、边界与源码快照 | 选择、搜索、展开、键盘导航与源码展示 |
| 样式检查 | 读取实际属性、声明来源、校验并应用或撤销临时覆盖 | 编辑草稿、标签页、颜色编辑和确认流程 |
| 屏幕取色 | 平台可用性、请求、取消和结果 | 在用户操作后发起，核对结果是否仍属于当前编辑会话 |

只有框架确实无法提供、且必须使用 native 的应用能力，才考虑在 `app` 下扩展。不要默认注册 `app.selection`、`app.colors` 等应用状态对象。

## 迁移边界

当前仍有 C++ 宿主和面板模型。`preview_session`、`jsx_builder`、`inspection_tree` 和文件选择器是梳理通用框架能力的输入，不等于已有相应的公开 JS 接口。`elements_controller` 的搜索与展开、`styles_controller` 的面板策略和颜色编辑状态应随页面迁入 JS，避免两端双写。标题栏同步命中只读取已提交几何，不调用 JS。

工作台与取色工具目前仍使用独立宿主的 `__eltMessages`。后续通用跨语言接口使用 `method / var / event`，复用 Core 类型化事件与 UI 队列，不为每个面板增加字符串命令。JS 管理订阅者；卸载时取消订阅。切换会话后不再接受旧节点、旧样式编辑和旧取色结果。被预览应用不得获得工作台的文件、屏幕或检查权限。
