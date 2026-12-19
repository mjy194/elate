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
The public `elt.window.configure(title, decorations)` and `elt.window.setUiScale(scale)`
are available independently of the renderer. `setUiScale` changes application content
scale in the range `0.5`–`3`; it is multiplied by the monitor DPI and does not change
the native window's logical client size. Timers and a monotonic clock are installed before bundle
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

### Preview styles and focus

The stylesheet accepts `font-family` for a single native role: `system-ui`,
`"Space Mono"`, `"Space Grotesk"` or `Ubuntu`. Native font lookup falls back
when a face is not installed; the adapter does not load web fonts. Use
`font-weight: 400|500|600|700` (or `normal`/`bold`), including as `fontWeight`
in inline style. Explicit `fontWeight` takes precedence over the older
boolean `bold` style.

Declare `box-sizing: border-box` (or `style={{boxSizing: 'border-box'}}`) to include a uniform
`border-width` in the control's layout. Explicit width/height include border and layout padding;
intrinsic measurement adds the border around the native desired size. A transparent border reserves
the same space. Children are arranged inside it, while the control itself can be picked on its
border. The default `-elate-overlay` keeps existing native stroke-only styles unchanged. This subset
has no CSS `content-box`, per-edge declarations, or CSS margins.

A `<column focusable>` or `<view focusable>` enters Tab traversal and gets
focus when its surface is clicked. It is not an action and does not turn
child buttons into card-wide clicks. Use `-elate-hover-border-color` (inline
`hoverBorderColor`) with a nonzero `border-width` to indicate pointer hover or
keyboard focus. This property works without a browser or CSS pseudo-classes.

### Native stroke icons

`<icon strokes="4 9 12 17 20 9" style={{ color: '#0037B0' }} />` draws connected integer coordinate pairs on a 24 × 24 grid. Use `;` to start a disconnected stroke. The control has a natural size of 20 dp, supports the normal width, height and color styles, and centers its artwork in the resolved bounds. There is no SVG loader, and the application provides the artwork.

For filled artwork, pass `outline="0 0 960 0 480 960"` instead of strokes. Coordinates are on a
960 × 960 grid, semicolons delimit closed contours, and counter-wound contours cut holes. The
native renderer antialiases and tints the silhouette against the actual background at the current
DPI. This icon primitive supports up to 512 vertices, 8192 input bytes and a 256 × 256 physical
pixel box; it is not a general-purpose SVG parser. A non-empty outline takes precedence over strokes.


### Portable color picker

`ColorPicker` from `elate/react/color-picker` is a reusable React component, not a window or a built-in C++ editor.
Pass `initialColor` when starting an editing session, `onPreview(color)` for live updates, `onCommit(color)`
to keep a valid value, and `onCancel()` to restore the consumer's saved state. Mount with a new key when the
target changes. Colors crossing this boundary are uppercase `#RRGGBB` or `#RRGGBBAA` (straight sRGB).
HEX, RGB and HSL are alternate editing formats for the same value; changing formats does not round-trip via display text.
Set `initialFormat` (HEX, RGB or HSL) and consume `onFormatChange(mode)` or `onPresentation(label)` to remember the format or display the valid formatted value alongside the canonical color.
An optional `requestSample()` returns a promise resolving to an sRGB color (or null when cancelled). No sampler is
installed by default, and a reply arriving after commit, cancel or unmount is discarded.

The component uses three small host primitives. `gradientField` takes a space-separated list of 1–7 equally spaced
horizontal color `stops`, optional `bottomColor` and `checkerSize` (dp). With `axes={1}` or `axes={2}`, it
proposes normalized `{x,y}` via `onChange`; `x` and `y` are controlled props and vertical coordinates increase
downwards. Arrow keys propose 1% steps (Shift: 10%); Home/End address the horizontal endpoints. An `axes={0}`
field is read-only and not focusable. `iconButton` draws a supplied vector outline with native button interaction.
`stack` lays out children over the same box, in render order, for local overlay menus.
