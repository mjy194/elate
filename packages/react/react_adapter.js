import { useLayoutEffect } from 'react';
import Reconciler from 'react-reconciler';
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

function apply(handle, kind, props) {
  if (kind === 'text' || kind === 'button') host.text(handle, label(kind, props));
  if (kind === 'column' || kind === 'row')
    host.setProps(handle, { padding: props.padding ?? 0, gap: props.gap ?? 0 });
  if (kind === 'grid')
    host.setProps(handle, { padding: props.padding ?? 0, gap: props.gap ?? 0, columns: props.columns ?? 2 });
  if (kind === 'slider') host.sliderValue(handle, props.value);
  host.enabled(handle, !props.disabled);
}

function bindHandler(handle, kind, props) {
  if (kind === 'button')
    host.onClick(handle, typeof props.onClick === 'function'
      ? () => renderer.discreteUpdates(props.onClick)
      : undefined);
  if (kind === 'slider')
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
  removeChild: host.remove,
  removeChildFromContainer: host.remove,
  // The host starts empty and persists across React mount/unmount.
  clearContainer: no,
  detachDeletedInstance: noop,
  finalizeInitialChildren: (handle, kind) => kind === 'button' || kind === 'slider',
  commitMount(handle, kind, props) { bindHandler(handle, kind, props); },
  commitUpdate(handle, kind, previous, next) {
    apply(handle, kind, next);
    if (kind === 'button' || kind === 'slider') handlerUpdates.push([handle, kind, next]);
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
