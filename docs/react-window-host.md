# React Root、Portal 与 Window Host

本文先区分 React 调和目标、Elate 内容/呈现对象和 C++ scene 处理器，再按使用场景决定是否需要多个 React container。**Scene 不是 React container，也不是 Window 身份。**

## 1. 四种不同的“容器/场景”

| 名词 | 是什么 | 自己拥有什么 | 通常谁拥有它 |
| --- | --- | --- | --- |
| React Root / Fiber Root | React 更新和组件身份的根 | Fiber、hooks state、context、effects | React renderer |
| React host container | renderer 向 native host 插入 host nodes 的目标，`createContainer` 创建一个 React root | React root 的 native root handle | `react-reconciler` |
| Portal target | `createPortal(children, target)` 使用的次级 native 插入目标 | host container/root handle；Portal Fiber 仍属于来源 Fiber Root | 来源 React Root |
| Elate logical Window | 稳定的逻辑窗口身份、owner、事件和关闭生命周期 | title/mode/关系及 presentation 状态 | `elt::app` / 调用方 |
| C++ `ctrl_scene` | 某个 `uitree` root 上的布局、绘制与几何命中 | 布局 frame | 框架或 window host |
| C++ `input_router` | 基于场景路由指针和按键，派发控件事件 | focus、hover、capture | 每个交互场景各一个 |
| native presentation | Window 当前的 embedded surface 或 owned platform handle | 屏幕区域、剪裁、DPI 和窗口管理器关系 | private platform backend |

所以“有多个 scene”并不能推出“有多个 React container”。scene 可以重建；Window 身份与 Fiber 身份都不能依赖 scene 对象的地址。

## 2. 场景矩阵

| 场景 | React 结构 | JS/runtime | 是否要多个 React root/container | 关键理由 |
| --- | --- | --- | --- | --- |
| 普通 App、Page、Component | 一个 React 树 | 一个 App runtime | 否 | 组件和 View 正常嵌套就够 |
| MDI/分屏文档，共享 App 状态 | 一个 React 树；每个逻辑窗口可用 Portal target | 一个 runtime | 通常不需要多个 root；Portal target 仅在 host 挂载边界需要时使用 | 切换 embedded/owned 必须保留同一 Fiber/hooks state |
| 一个窗口的浮动工具面板 | 同一树中的逻辑 Window/Portal | 一个 runtime | 通常不需要多个 root | panel 和工作区共享 context、selection 和 services |
| Preview 中运行**另一个应用** | 宿主树 + guest app 自己的 React 树 | guest 要隔离的全局对象、timer、样式/控件树 | 是，前提是每个运行环境用独立 React Root | 它是第二个 App，不只是同一 App 的子窗口 |
| 完全独立的第二个 Elate App | 独立 React Root | 独立 App runtime | 是 | 独立状态、模块全局和退出生命周期 |
| 不可信插件 | Root 分离不足以提供安全 | 还需要进程/权限 sandbox | 多 Root 不是安全隔离 | 不能将 React container 当安全边界 |

**多个 React root/container 解决的是多个 React 应用根的初始化、更新和卸载边界。** 它们本身不解决 Window 的 owner、裁剪、native 表面、输入或 detach/attach，也不让两个 root 之间的组件自动保留 state。若只是把同一个文档从 parent root 移到另一个 root，通常会 unmount/remount。

Portal 解决的是**同一 Fiber 树将 host 子树写入另一个稳定 target**。它让 Fiber/context/state 仍归来源 root 管理；并不会为目标创建 JS runtime 或 App。Portal 目标在 detach/attach 时应稳定，不能因呈现模式变化而换掉 target。

## 3. 对 nested `<Window>` 的建议

同一 App 的 nested Window 应保持在**同一 Fiber Root**：

```text
one Fiber Root
├── Window A content
├── Window B Portal ───────────────┐
└── shared context/state           │
                                   ↓ stable native target
                           logical Window B
                            ├── ctrl_scene root
                            ├── input_router
                           └── embedded | owned presentation
```

- Window record 是 Logical Window 的 native descriptor，需有稳定 key/identity；目前使用 `node_id + generation` 是临时关联，跨树重建稳定性不足，后续需要 JS opaque Window handle。
- 首次 mount 时准备 Window Host / Portal target，并在 commit 后绑定逻辑 Window。unmount 时按顺序 detach route、卸载子树、销毁 scene/presentation。
- `mode` 是 Window presentation 状态。embedded↔owned 只切换呈现，不应替换 Fiber root、Portal target 或 child container。
- React commit 只记录声明变更；创建/销毁 native handle、运行 detach/attach 必须在 UI safe point。
- Window Host 用 `ctrl_scene` 布局和绘制，用 `input_router` 路由输入。嵌套窗口独立保存焦点和捕获状态，共享宿主的 JS 按键回调机制。

## 4. 什么时候确实需要第二个 React Root

当客体是第二个 App（例如 Viewer 加载任意 bundle）时，独立 root/runtime 有意义：客体有自己的 global、timer、stylesheet、uitree 和 teardown。它可以被呈现为 embedded/owned Window，但 Window mode 不是 Runtime 隔离本身。

当前 `react_host::create_window_scene()` 只为同一个 `react_host` / `uitree` 创建另一个 native `ctrl_scene` root；它**不是**另一个 React root，也不是 Portal。当前 nested Window record 同步和 mode 切换仍沿同一 React root 运行。这个实现可以验证 scene/presentation 路径，但并未实现 React multi-container。

## 5. 当前状态与下一步

| 能力 | 状态 |
| --- | --- |
| App 的一个 UI loop、多顶层窗口 | 已实现 |
| C++ embedded Window 的裁剪/输入/焦点/生命周期 | 已实现 |
| embedded↔owned 的同一 logical `wnd` 转换 | 已实现，native owner 是平台适配 hint |
| React nested Window record、独立 `ctrl_scene` root | 已接入，同一个 React root/uitree |
| 同一 Fiber Root 下 Portal target/window host | 尚未实现 |
| nested mode 驱动 owned↔embedded | 已在 safe point 同步，但 needs stable Window handle and Portal target |
| guest bundle 独立 React root/runtime | 顶层 React host 已存在；guest host 是否作为内嵌 App 完整呈现仍在接线 |

下一步不要先创建第二个 React Root 来承载同一 App 的 nested Window。应验证 vendored reconciler 的 `createPortal()` 与 custom host container 契约：建立稳定 Portal target、同 root 更新/卸载测试，断言 Window 子组件 mount 次数为一次，状态、context、effect cleanup 和订阅在 detach/attach 后保留。通过后再接入 Window record 的真实 native handle；若 Portal target 无法稳定工作，暂停实现并重新确定 renderer host contract，而不是用两个 Root 假装等价。
