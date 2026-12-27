# 类型化事件与生命周期

Elate 的 C++ 事件不要求继承基类，也不使用字符串或全局 ID 表；用
`std::type_index` 区分事件类型。事件由理解它的模块定义。

- 用 `ctrl::on<T>()` 订阅控件事件，或用 `ctrl::events()` 取得弱事件目标。
  控件场景验证挂载和启用状态后，在按钮实例上发出 `core::event::ctrl::click`。
  React 的 `onClick` 仍通过同一条桥接路径，现有写法不变。
  按 Tab / Shift+Tab 可移动控件焦点，Enter 或 Space 激活按钮时
  仍派发这个 `click`，不需要页面再订阅键盘事件。
- 应用为窗口、工作区或文档自己持有一个 `core::event_scope`。
  范围广播不需要指定目标控件或发布者，也不冒泡或遍历控件树。
  原生窗口通知继续使用独立的 `ui::wnd_event`。

```cpp
struct doc_saved { std::uint64_t _id; };

elt::core::event_scope workspace;
auto status_sub = workspace.on<doc_saved>(update_status);
auto log_sub = workspace.on<doc_saved>(write_log);
workspace.emit(doc_saved{17});
```

必须保留 `on<T>()` 返回的移动专用 `subscription`；销毁或
`reset()` 会退订。接收方在销毁成员前应解除订阅（可在析构开头
`reset()`，或让订阅成员按析构顺序先销毁且不在析构体重入派发）。
句柄不会保活接收方或范围。控件从树中删除或范围销毁后，
相应订阅全部失效。派发期间退订的处理器会被跳过；刚注册的处理器
不会进入当前这次同步派发。调用按注册顺序；处理器抛异常会终止
这次派发并向调用方传播。订阅、退订和同步派发只在 UI 线程执行。

## 异步投递

`core::event_queue` 由 UI 线程持有，可通过 `runtime::wnd_tasks::_events`
接入窗口循环。后台线程只持有 `event_poster` 和目标的弱事件句柄：

```cpp
auto poster = queue.poster();
auto target = workspace.target();
// 在后台确认文档写入成功：
poster.post(target, doc_saved{17});
```

队列持有事件值，不保存接收回调；事件字段也应拥有自己的数据，
不要传借用的 `string_view` 或裸对象指针。后台投递唤醒空闲的原生
事件泵，UI 线程按队列顺序派发，执行时间在原生消息批次之后、
准备新帧之前。以派发时仍有效的订阅为准；目标已销毁则丢弃。
队列已销毁时，弱投递句柄安全返回 `false`。`post()` 返回
`true` 只表示入队，不保证目标之后仍存在。
