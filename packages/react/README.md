# Elate React host adapter

The optional React integration uses React 19.2.3 with react-reconciler 0.33.0.
The entry is `react_adapter.js`. It maps mutation commits directly to the C++ retained tree. The public native
shapes in this prototype are `<view>`, `<text>` and `<button>`; text and
button accept a text/number label, and button supports `onClick`.

The QuickJS host has no browser or Node APIs. It pumps Promise jobs and due
timers on one thread. It runs trusted bundles, starts with one empty root, and
is not a production event loop. Hydration, portals and Suspense/Offscreen are outside this milestone.
React receives opaque weak control handles rather than numeric node IDs.
Native code owns mounted nodes; a wrapper finalized for an abandoned candidate
lets native code reclaim its unattached subtree at the next host boundary.
The public `elt.window.configure(title, decorations)` is available independently
of the renderer. Timers and a monotonic clock are installed before bundle
evaluation and run on the same UI thread as input and drawing.

`Window` is an exported React component for the single desktop window. It
commits `title` and `decorations` before native creation. Use `custom` (the default Elate title bar),
`system` (native decoration), or `none` (no decoration).
The desktop shell owns native handles, drawing and requests to the window
manager; these are not React host nodes. Options are fixed after native
creation in this prototype, and nested/multiple windows are not supported.

`<column padding={20} gap={8}>` stacks children vertically and constrains their size.
Both lengths default to zero and scale with host DPI. `<view>` remains a plain
zero-spacing container. `<button>` is backed by the reusable C++ button control.
