import assert from 'node:assert/strict';
import { beforeEach, describe, it } from 'node:test';
import { createElement, useState } from 'react';

let nextHandleId = 1;
const state = {
  handles: [],
  texts: [],
  styles: [],
  propsCalls: [],
  keyDownCalls: [],
  clickCalls: [],
  changeCalls: [],
  errors: [],
  loadedSheets: [],
  replacedSheets: [],
  windowConfigures: [],
  beginCommits: 0,
  endCommits: 0,
  onClickHook: null,
};

function resetState() {
  state.handles = [];
  state.texts = [];
  state.styles = [];
  state.propsCalls = [];
  state.keyDownCalls = [];
  state.clickCalls = [];
  state.changeCalls = [];
  state.errors = [];
  state.loadedSheets = [];
  state.replacedSheets = [];
  state.windowConfigures = [];
  state.beginCommits = 0;
  state.endCommits = 0;
  state.onClickHook = null;
}

const rootHandle = { id: 0, kind: 'root', children: [] };

const mockHost = {
  root: rootHandle,
  beginCommit() {
    state.beginCommits += 1;
    return null;
  },
  endCommit() {
    state.endCommits += 1;
  },
  create(kind) {
    const handle = { id: nextHandleId++, kind, children: [] };
    state.handles.push(handle);
    return handle;
  },
  text(handle, text) {
    state.texts.push({ handle, text });
  },
  applyStyle(handle, className, style, attrs) {
    state.styles.push({ handle, className, style, attrs });
  },
  setProps(handle, props, ...rest) {
    state.propsCalls.push({ handle, props, rest });
  },
  sliderValue() {},
  enabled() {},
  move(parent, child, before) {
    const idx = parent.children.indexOf(child);
    if (idx !== -1) parent.children.splice(idx, 1);
    if (before) {
      const beforeIdx = parent.children.indexOf(before);
      if (beforeIdx !== -1) {
        parent.children.splice(beforeIdx, 0, child);
        return;
      }
    }
    parent.children.push(child);
  },
  remove(parent, child) {
    const idx = parent.children.indexOf(child);
    if (idx !== -1) parent.children.splice(idx, 1);
  },
  onKeyDown(handle, fn) {
    state.keyDownCalls.push({ handle, fn });
  },
  onClick(handle, fn) {
    state.clickCalls.push({ handle, fn });
    if (state.onClickHook) {
      state.onClickHook(handle, fn);
    }
  },
  onChange(handle, fn) {
    state.changeCalls.push({ handle, fn });
  },
  reportError(message) {
    state.errors.push(message);
  },
  loadStyleSheet(source, filename, replace) {
    state.loadedSheets.push({ source, filename, replace });
  },
  replaceStyleSheets(entries) {
    state.replacedSheets.push(entries);
  },
};

globalThis.__elateReactHost = mockHost;
globalThis.elt = {
  window: {
    configure(title, decorations, width, height, mode) {
      state.windowConfigures.push({ title, decorations, width, height, mode });
    },
  },
};

const { Window, loadStyleSheet, registerStyleSource, render, setStyleSheet } = await import(
  '../react_adapter.js'
);

async function flush() {
  for (let i = 0; i < 4; ++i) {
    await new Promise(resolve => setTimeout(resolve, 0));
  }
}

describe('react_adapter.js', () => {
  beforeEach(async () => {
    render(null);
    await flush();
    resetState();
  });

  it('validates text/button labels and rejects non-string/non-number values', async () => {
    render(
      createElement(
        'column',
        null,
        createElement('text', null, 'hello'),
        createElement('button', { text: 42 }),
      ),
    );
    await flush();

    const latestTextByKind = new Map(state.texts.map(entry => [entry.handle.kind, entry.text]));
    assert.equal(latestTextByKind.get('text'), 'hello');
    assert.equal(latestTextByKind.get('button'), '42');
    assert.equal(state.errors.length, 0);

    render(createElement('text', null, { invalid: true }));
    await flush();

    assert.ok(state.errors.length >= 1);
    assert.match(state.errors[0], /TypeError: Elate text accepts only a text label/);
  });

  it('enforces stylesheet guard checks and resolves registered filenames', () => {
    assert.throws(() => registerStyleSource(123, 'a.css'), {
      name: 'TypeError',
      message: 'Expected CSS text and filename',
    });
    assert.throws(() => registerStyleSource('.a {}', null), {
      name: 'TypeError',
      message: 'Expected CSS text and filename',
    });
    assert.throws(() => loadStyleSheet(42), {
      name: 'TypeError',
      message: 'Elate CSS expects a style sheet string',
    });
    assert.throws(() => setStyleSheet({}), {
      name: 'TypeError',
      message: 'Elate CSS expects a style sheet string',
    });

    const css = '.card { padding: 8px; }';
    assert.equal(registerStyleSource(css, 'theme.css'), css);

    loadStyleSheet(css);
    assert.deepEqual(state.loadedSheets, [{ source: css, filename: 'theme.css', replace: false }]);

    setStyleSheet(css);
    assert.deepEqual(state.replacedSheets, [[[css, 'theme.css']]]);

    const originalLoad = mockHost.loadStyleSheet;
    delete mockHost.loadStyleSheet;
    try {
      assert.throws(() => loadStyleSheet('.b {}'), {
        name: 'Error',
        message: 'native stylesheet bridge missing',
      });
    } finally {
      mockHost.loadStyleSheet = originalLoad;
    }
  });

  it('tracks keyBindings in WeakSet and detaches onKeyDown only once when removed', async () => {
    const events = [];
    const onKeyDown = event => {
      events.push(event);
      return event === 'Enter';
    };

    render(createElement('view', { onKeyDown }));
    await flush();

    assert.ok(state.keyDownCalls.length >= 1);
    const { handle, fn } = state.keyDownCalls.at(-1);
    assert.equal(typeof fn, 'function');
    assert.equal(fn('Enter'), true);
    assert.equal(fn('Escape'), false);
    assert.deepEqual(events, ['Enter', 'Escape']);

    // Removing onKeyDown should detach exactly once.
    state.keyDownCalls.length = 0;
    render(createElement('view', { className: 'updated-1' }));
    await flush();

    assert.equal(state.keyDownCalls.length, 1);
    assert.equal(state.keyDownCalls[0].handle, handle);
    assert.equal(state.keyDownCalls[0].fn, undefined);

    // Subsequent updates without onKeyDown must not call host.onKeyDown again.
    render(createElement('view', { className: 'updated-2' }));
    await flush();

    assert.equal(state.keyDownCalls.length, 1);
  });

  it('calls host.endCommit in resetAfterCommit finally and clears handlerUpdates when bindHandler throws', async () => {
    function CounterButton() {
      const [count, setCount] = useState(0);
      return createElement('button', { onClick: () => setCount(c => c + 1) }, `Save ${count}`);
    }

    render(createElement(CounterButton));
    await flush();

    const triggerClick = state.clickCalls.at(-1)?.fn;
    assert.equal(typeof triggerClick, 'function');

    const commitsBefore = state.endCommits;
    let shouldThrow = true;
    state.onClickHook = () => {
      if (shouldThrow) {
        shouldThrow = false;
        throw new Error('bind failure');
      }
    };

    triggerClick();
    await flush();

    assert.equal(state.endCommits, commitsBefore + 1);
    assert.equal(state.beginCommits, state.endCommits);
    assert.ok(state.errors.some(msg => msg.includes('Error: bind failure')));

    // Next commit should succeed cleanly and not replay the failed handler update.
    const clickCountBefore = state.clickCalls.length;
    render(createElement('view', { className: 'after-error' }));
    await flush();

    assert.equal(state.clickCalls.length, clickCountBefore);
    assert.equal(state.beginCommits, state.endCommits);
  });

  it('formats errors in report() both with and without stack traces', async () => {
    function ThrowsError() {
      throw new Error('with-stack-boom');
    }
    render(createElement(ThrowsError));
    await flush();

    assert.ok(state.errors.length >= 1);
    assert.ok(state.errors[0].includes('Error: with-stack-boom\n'));

    state.errors = [];
    function ThrowsPlainValue() {
      throw 'plain-string-error';
    }
    render(createElement(ThrowsPlainValue));
    await flush();

    assert.ok(state.errors.length >= 1);
    assert.equal(state.errors[0], 'plain-string-error');
  });

  it('validates Window mode and separates top-level configure from nested Window host nodes', async () => {
    render(
      createElement(
        Window,
        { title: 'Main', decorations: 'system', width: 640, height: 480, mode: 'top_level' },
        createElement(
          Window,
          { title: 'Child', mode: 'embedded', className: 'panel' },
          createElement('text', null, 'inside'),
        ),
      ),
    );
    await flush();

    assert.deepEqual(state.windowConfigures, [
      { title: 'Main', decorations: 'system', width: 640, height: 480, mode: 'top_level' },
    ]);
    assert.ok(
      state.styles.some(
        entry => entry.handle.kind === 'window' && entry.className === 'panel window-embedded',
      ),
    );
    assert.ok(
      state.propsCalls.some(
        entry =>
          entry.handle.kind === 'window' &&
          entry.props.windowTitle === 'Child' &&
          entry.props.windowMode === 'embedded',
      ),
    );

    state.errors = [];
    render(createElement(Window, { mode: 'popup' }));
    await flush();

    assert.ok(state.errors.length >= 1);
    assert.match(state.errors[0], /TypeError: Window mode must be top_level, embedded, or owned/);
  });
});
