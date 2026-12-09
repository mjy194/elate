import { useLayoutEffect } from 'react';
import Reconciler from 'react-reconciler';
import { sourceOf } from './inspect_source.js';
import { parseStyleSheet, resolveDeclarations } from './style_sheet.js';
import { inspectorStyles, authoredStyles } from './inspector_styles.js';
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

let sheet = parseStyleSheet('');
let activeTheme = '';
let themeQueued = false;
let removedStyledNodes = false;
const styledNodes = new Map();

const inspectStyles = globalThis.__elateInspector?.cascade;
function applyStyle(handle, kind, props, themeRefresh = false) {
  const inspected = inspectStyles && host.isAttached(handle);
  const layoutNode = kind === 'column' || kind === 'row' || kind === 'grid';
  // The Viewer shell itself mainly uses inline numeric styles. Avoid making
  // Inspector source records for ordinary, uninspected native components.
  let resolved;
  if (!inspected && !props.className && !Object.keys(props.style??{}).some(k=>/^(?:margin|padding)(?:Left|Right|Top|Bottom)$/.test(k))) {
    resolved={...props.style};
    if(layoutNode) {
      for(const name of kind==='grid'?['padding','gap','columns']:['padding','gap'])
        if(props[name]!=null) resolved[name]=props[name];
    }
    for(const name of Object.keys(resolved)) if(resolved[name]==null) delete resolved[name];
  } else {
    const rows=authoredStyles(kind,props,sheet,activeTheme);
    resolved=inspected ? inspectorStyles(handle, rows, inspectStyles, () => applyStyle(handle, kind, props, true)) : resolveDeclarations(rows);
  }
  const { gap, columns, ...style } = resolved;
  if (layoutNode) {
    const authored={padding:style.padding,gap};
    const layout={padding:style.padding??0,gap:gap??0};
    delete style.padding;
    if (kind === 'grid') {
      authored.columns = columns;
      layout.columns = authored.columns ?? 2;
    }
    host.setProps(handle, layout, themeRefresh, authored);
  }
  host.style(handle, style, themeRefresh);
}

function scheduleThemeUpdate() {
  if (themeQueued) return;
  themeQueued = true;
  Promise.resolve().then(() => {
    themeQueued = false;
    host.beginCommit();
    try {
      for (const [handle, [kind, props]] of styledNodes)
        if (host.isAttached(handle)) applyStyle(handle, kind, props, true);
        else styledNodes.delete(handle);
    } finally {
      host.endCommit();
    }
  }).catch(report);
}

const sources = new Map();
export function registerStyleSource(source, file) {
  if (typeof source !== 'string' || typeof file !== 'string') throw new TypeError('Expected CSS text and filename');
  sources.set(source, file);
  return source;
}
export function setStyleSheet(source, filename = sources.get(source) ?? '') {
  sheet = parseStyleSheet(source, filename);
  scheduleThemeUpdate();
}

export function setTheme(name) {
  if (typeof name !== 'string') throw new TypeError('theme name must be a string');
  if (name === activeTheme) return;
  activeTheme = name;
  scheduleThemeUpdate();
}

function trackStyle(handle, kind, props) {
  if (props.className) styledNodes.set(handle, [kind, props]);
  else styledNodes.delete(handle);
}

function removeChild(parent, child) {
  host.remove(parent, child);
  removedStyledNodes = true;
}

function apply(handle, kind, props) {
  globalThis.__eltMessages?.mark?.(handle, props.uiTag ?? '');
  if (kind === 'text' || kind === 'button') host.text(handle, label(kind, props));
  applyStyle(handle, kind, props);
  if (kind === 'view' || kind === 'column')
    host.setProps(handle, { focusable: props.focusable ?? false }, false, { focusable: props.focusable });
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
      if (removedStyledNodes) {
        removedStyledNodes = false;
        for (const handle of styledNodes.keys())
          if (!host.isAttached(handle)) styledNodes.delete(handle);
      }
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
  detachDeletedInstance: handle => styledNodes.delete(handle),
  finalizeInitialChildren: (handle, kind, props) => Boolean(inspectStyles) || kind === 'button' || kind === 'slider' || kind === 'iconButton' || kind === 'gradientField' || Boolean(props.className || props.onKeyDown),
  commitMount(handle, kind, props) {
    if (inspectStyles) applyStyle(handle, kind, props);
    trackStyle(handle, kind, props);
    bindHandler(handle, kind, props);
  },
  commitUpdate(handle, kind, previous, next) {
    apply(handle, kind, next);
    trackStyle(handle, kind, next);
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

// One top-level native window per host in V1. Apply options only after the render commits.
export function Window({ title = 'Elate', decorations = 'custom', width, height, children }) {
  useLayoutEffect(() => {
    elt.window.configure(title, decorations, width, height);
  }, [title, decorations, width, height]);
  return children;
}
