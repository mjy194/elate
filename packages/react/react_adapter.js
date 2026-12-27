import { createContext, createElement, useContext, useLayoutEffect } from 'react';
import Reconciler from 'react-reconciler';
import { sourceOf } from './inspect_source.js';
import { ConcurrentRoot, DefaultEventPriority, NoEventPriority } from 'react-reconciler/constants';

const host = globalThis.__elateReactHost;
const noop = () => {};
const no = () => false;
const context = {};
let priority = NoEventPriority;
let handlerUpdates = [];

function label(kind, props) {
  const value = props.children ?? props.text ?? '';
  if (typeof value !== 'string' && typeof value !== 'number')
    throw new TypeError(`Elate ${kind} accepts only a text label`);
  return String(value);
}

function applyStyle(handle, kind, props) {
  const layoutNode = kind === 'column' || kind === 'row' || kind === 'grid';
  let attrs;
  if (layoutNode) {
    attrs = {};
    if (props.padding != null) attrs.padding = props.padding;
    if (props.gap != null) attrs.gap = props.gap;
    if (kind === 'grid' && props.columns != null) attrs.columns = props.columns;
  }
  host.applyStyle(handle, props.className ?? '', props.style, attrs);
}

const sources = new Map();
export function registerStyleSource(source, file) {
  if (typeof source !== 'string' || typeof file !== 'string') throw new TypeError('Expected CSS text and filename');
  sources.set(source, file);
  return source;
}

// Register one stylesheet into the native C++ style engine. Later rules are
// appended; loading the same filename replaces that sheet instead of stacking it.
export function loadStyleSheet(source, filename = sources.get(source) ?? '') {
  if (typeof source !== 'string') throw new TypeError('Elate CSS expects a style sheet string');
  if (typeof host.loadStyleSheet !== 'function') throw new Error('native stylesheet bridge missing');
  host.loadStyleSheet(source, filename, false);
}

// Compatibility entry: old callers replace the active set with one sheet.
export function setStyleSheet(source, filename = sources.get(source) ?? '') {
  if (typeof source !== 'string') throw new TypeError('Elate CSS expects a style sheet string');
  host.replaceStyleSheets([[source, filename]]);
}

function removeChild(parent, child) {
  host.remove(parent, child);
}

function apply(handle, kind, props) {
  globalThis.__eltMessages?.mark?.(handle, props.uiTag ?? '');
  if (kind === 'text' || kind === 'button') host.text(handle, label(kind, props));
  applyStyle(handle, kind, props);
  if (kind === 'view' || kind === 'column' || kind === 'window')
    host.setProps(handle, { focusable: props.focusable ?? false }, false, { focusable: props.focusable });
  if (kind === 'window')
    host.setProps(handle, {windowTitle: props.windowTitle ?? '', windowMode: props.windowMode ?? 'embedded'});
  if (kind === 'button') host.setProps(handle, { flat: props.flat ?? false });
  if (kind === 'slider') {
    host.setProps(handle, { trackOnly: props.trackOnly ?? false });
    host.sliderValue(handle, props.value);
  }
  if (kind === 'gradientField') host.setProps(handle, { stops: props.stops ?? '#000000', bottomColor: props.bottomColor ?? 'transparent', checkerSize: props.checkerSize ?? 0, axes: props.axes ?? 0, x: props.x ?? 0, y: props.y ?? 0 });
  if (kind === 'icon' || kind === 'iconButton') host.setProps(handle, { strokes: props.strokes ?? '', outline: props.outline ?? '' });
  host.enabled(handle, !props.disabled);
}

const keyBindings = new WeakSet();
function bindHandler(handle, kind, props) {
  if (typeof props.onKeyDown === 'function') {
    host.onKeyDown(handle, event => renderer.discreteUpdates(() => props.onKeyDown(event)) === true);
    keyBindings.add(handle);
  } else if (keyBindings.delete(handle)) {
    host.onKeyDown(handle, undefined);
  }
  if (kind === 'button' || kind === 'iconButton')
    host.onClick(handle, typeof props.onClick === 'function'
      ? () => renderer.discreteUpdates(props.onClick)
      : undefined);
  if (kind === 'slider' || kind === 'gradientField')
    host.onChange(handle, typeof props.onChange === 'function'
      ? value => renderer.discreteUpdates(() => props.onChange(value))
      : undefined);
}

const report = error => {
  const message = String(error);
  host.reportError(error?.stack ? `${message}
${error.stack}` : message);
};

const renderer = Reconciler({
  rendererPackageName: 'elate',
  rendererVersion: '0.1.0',
  isPrimaryRenderer: true,
  supportsMutation: true,
  supportsPersistence: false,
  supportsHydration: false,
  getRootHostContext: () => context,
  getChildHostContext: () => context,
  getPublicInstance: handle => handle,
  prepareForCommit: host.beginCommit,
  resetAfterCommit() {
    const updates = handlerUpdates;
    handlerUpdates = [];
    try {
      for (const [handle, kind, props] of updates) bindHandler(handle, kind, props);
    } finally {
      host.endCommit();
    }
  },
  shouldSetTextContent: kind => kind === 'text' || kind === 'button',
  createInstance(kind, props) {
    const handle = host.create(kind);
    apply(handle, kind, props);
    return handle;
  },
  createTextInstance(text) {
    const handle = host.create('text');
    host.text(handle, text);
    return handle;
  },
  appendInitialChild: host.move,
  appendChild: host.move,
  appendChildToContainer: host.move,
  insertBefore: host.move,
  insertInContainerBefore: host.move,
  removeChild,
  removeChildFromContainer: removeChild,
  // The host starts empty and persists across React mount/unmount.
  clearContainer: no,
  detachDeletedInstance: noop,
  finalizeInitialChildren: (handle, kind, props) => Boolean(globalThis.__elateInspector) || kind === 'button' || kind === 'slider' || kind === 'iconButton' || kind === 'gradientField' || Boolean(props.onKeyDown),
  commitMount(handle, kind, props) {
    bindHandler(handle, kind, props);
  },
  commitUpdate(handle, kind, previous, next) {
    apply(handle, kind, next);
    if (kind === 'button' || kind === 'slider' || kind === 'iconButton' || kind === 'gradientField' || previous.onKeyDown || next.onKeyDown) handlerUpdates.push([handle, kind, next]);
  },
  commitTextUpdate(handle, previous, next) { host.text(handle, next); },
  resetTextContent: handle => host.text(handle, ''),
  scheduleTimeout: setTimeout,
  cancelTimeout: clearTimeout,
  noTimeout: -1,
  supportsMicrotasks: true,
  scheduleMicrotask: fn => { Promise.resolve().then(fn).catch(report); },
  setCurrentUpdatePriority: next => { priority = next; },
  getCurrentUpdatePriority: () => priority,
  resolveUpdatePriority: () => priority || DefaultEventPriority,
  shouldAttemptEagerTransition: no,
  trackSchedulerEvent: noop,
  resolveEventType: () => null,
  resolveEventTimeStamp: () => performance.now(),
  maySuspendCommit: no,
  maySuspendCommitOnUpdate: no,
  maySuspendCommitInSyncRender: no,
  NotPendingTransition: null,
  HostTransitionContext: { _currentValue: null, _currentValue2: null },
});

// The Viewer is the only host that installs this capability. Keep Fiber access
// here, next to the pinned react-reconciler; the native inspector receives a flat snapshot.
if (globalThis.__elateInspector && !globalThis.__REACT_DEVTOOLS_GLOBAL_HOOK__) {
  const inspect = globalThis.__elateInspector;
  const ids = new WeakMap();
  let nextId = 0;
  function identify(fiber) {
    let id = ids.get(fiber) ?? ids.get(fiber.alternate);
    if (id === undefined) id = ++nextId;
    ids.set(fiber, id);
    return id;
  }
  function nameOf(type) {
    for (let n = 0; type && n < 4; ++n, type = type.type ?? type.render) {
      if (typeof type === 'string') return type;
      if (typeof type.displayName === 'string' && type.displayName) return type.displayName;
      if (typeof type.name === 'string' && type.name) return type.name;
    }
  }
  function previewProps(props) {
    if (!props || typeof props !== 'object') return undefined;
    const result = Object.create(null);
    let count = 0;
    for (const key of Object.keys(props)) {
      if (key === 'children' || key === 'strokes' || key === 'outline' || key.length > 128) continue;
      const value = Object.getOwnPropertyDescriptor(props, key)?.value;
      if (value === undefined) continue;
      if (value === null || typeof value === 'boolean' || typeof value === 'number')
        result[key] = String(value);
      else if (typeof value === 'string')
        result[key] = JSON.stringify(value.slice(0, 128));
      else
        result[key] = typeof value === 'function' ? '[function]' : '[object]';
      if (++count === 12) break;
    }
    return result;
  }
  globalThis.__REACT_DEVTOOLS_GLOBAL_HOOK__ = {
    supportsFiber: true,
    inject: () => 1,
    onCommitFiberRoot(_renderer, root) {
      inspect.begin();
      const pending = root.current.child ? [[root.current.child, 0]] : [];
      let count = 0;
      while (pending.length && count < 4096) {
        const [fiber, parent] = pending.pop();
        // HostComponent and HostText in react-reconciler 0.33 (React 19.2).
        const native = fiber.tag === 5 || fiber.tag === 6;
        const name = nameOf(fiber.elementType) ?? nameOf(fiber.type)
          ?? (fiber.tag === 6 ? '#text' : fiber.tag === 7 ? 'Fragment' : undefined);
        let id = parent;
        if (name) {
          id = identify(fiber);
          inspect.row(id, parent, name.slice(0, 256), native ? fiber.stateNode : undefined,
                      previewProps(fiber.memoizedProps), ...(sourceOf(fiber.memoizedProps) ?? []));
          ++count;
        }
        if (fiber.sibling) pending.push([fiber.sibling, parent]);
        if (fiber.child) pending.push([fiber.child, id]);
      }
      inspect.end();
    },
  };
  renderer.injectIntoDevTools();
}

const container = renderer.createContainer(host.root, ConcurrentRoot, null, false, null, '',
                                           report, report, report, noop);
export function render(element) { renderer.updateContainer(element, container, null, null); }

const windowContext = createContext(false);

// The outer Window configures the native host. Nested Windows are structural declarations
// for the next Window-host phase and must not overwrite the enclosing host options.
export function Window({ title = 'Elate', decorations = 'custom', width, height, mode = 'top_level', className, style,
  uiTag, children }) {
  if (mode !== 'top_level' && mode !== 'embedded' && mode !== 'owned')
    throw new TypeError('Window mode must be top_level, embedded, or owned');
  const nested = useContext(windowContext);
  useLayoutEffect(() => {
    if (!nested)
      elt.window.configure(title, decorations, width, height, mode);
  }, [nested, title, decorations, width, height, mode]);
  const content = createElement(windowContext.Provider, {value: true}, children);
  return nested ? createElement('window', {
    className: [className, `window-${mode}`].filter(Boolean).join(' '), style, uiTag,
    windowTitle: title, windowMode: mode,
  }, content) : content;
}
