import assert from 'node:assert/strict';
import { describe, it } from 'node:test';
import { Fragment, createElement, forwardRef, memo } from 'react';

let nextHandleId = 1;
const inspectorSnapshots = [];
let currentSnapshot = null;

globalThis.__elateInspector = {
  source(path) {
    return path === 'Demo.jsx' ? 3 : 0;
  },
  begin() {
    currentSnapshot = [];
  },
  row(id, parent, name, stateNode, props, docId, line, col) {
    currentSnapshot.push({ id, parent, name, stateNode, props, docId, line, col });
  },
  end() {
    inspectorSnapshots.push(currentSnapshot);
    currentSnapshot = null;
  },
};

const rootHandle = { id: 0, kind: 'root', children: [] };
globalThis.__elateReactHost = {
  root: rootHandle,
  beginCommit: () => null,
  endCommit: () => {},
  create(kind) {
    return { id: nextHandleId++, kind, children: [] };
  },
  text() {},
  applyStyle() {},
  setProps() {},
  sliderValue() {},
  enabled() {},
  move(parent, child) {
    parent.children.push(child);
  },
  remove(parent, child) {
    const idx = parent.children.indexOf(child);
    if (idx !== -1) parent.children.splice(idx, 1);
  },
  onKeyDown() {},
  onClick() {},
  onChange() {},
  reportError(msg) {
    throw new Error(`Unexpected host.reportError: ${msg}`);
  },
  loadStyleSheet() {},
  replaceStyleSheets() {},
};

const { registerSource } = await import('../inspect_source.js');
const { jsxDEV } = await import('../inspect_jsx_runtime.js');
const { render } = await import('../react_adapter.js');

async function flush() {
  for (let i = 0; i < 4; ++i) {
    await new Promise(resolve => setTimeout(resolve, 0));
  }
}

describe('react_adapter.js DevTools inspector hook', () => {
  it('installs __REACT_DEVTOOLS_GLOBAL_HOOK__ and resolves component names, wrappers, Fragment, and source locations', async () => {
    assert.ok(globalThis.__REACT_DEVTOOLS_GLOBAL_HOOK__);
    assert.equal(globalThis.__REACT_DEVTOOLS_GLOBAL_HOOK__.supportsFiber, true);

    registerSource('Demo.jsx', '<Panel />');

    function InnerButton({ label }) {
      return jsxDEV('text', { children: label }, undefined, false, {
        fileName: 'Demo.jsx',
        lineNumber: 10,
        columnNumber: 4,
      });
    }
    const MemoButton = memo(InnerButton);
    const ForwardedCard = forwardRef(function CardBody({ title }, _ref) {
      return createElement(
        'column',
        null,
        createElement(
          Fragment,
          { key: 'frag' },
          createElement(MemoButton, { label: title }),
          'loose-text',
        ),
      );
    });
    ForwardedCard.displayName = 'CustomCard';

    render(createElement(ForwardedCard, { title: 'Hello' }));
    await flush();

    assert.ok(inspectorSnapshots.length >= 1);
    const rows = inspectorSnapshots.at(-1);
    const names = rows.map(r => r.name);

    assert.ok(names.includes('CustomCard'));
    assert.ok(names.includes('Fragment'));
    assert.ok(names.includes('InnerButton'));
    assert.ok(names.includes('text'));
    assert.ok(names.includes('#text'));

    const textRow = rows.find(r => r.name === 'text');
    assert.equal(textRow.docId, 3);
    assert.equal(textRow.line, 10);
    assert.equal(textRow.col, 4);
    assert.equal(textRow.stateNode.kind, 'text');
  });

  it('truncates previewProps, enforces key cap and exclusions, and never invokes getters', () => {
    inspectorSnapshots.length = 0;

    let getterInvoked = false;
    const propsWithGetter = {
      children: 'ignored-children',
      strokes: '0 0 10 10',
      outline: '0 0 10 10',
      ['k'.repeat(129)]: 'ignored-long-key',
      flag: true,
      count: 42,
      empty: null,
      longText: 'x'.repeat(200),
      handler: () => {},
      nested: { a: 1 },
      p07: 7,
      p08: 8,
      p09: 9,
      p10: 10,
      p11: 11,
      p12: 12,
      p13: 13,
    };
    Object.defineProperty(propsWithGetter, 'dangerousGetter', {
      enumerable: true,
      get() {
        getterInvoked = true;
        throw new Error('getter must not be invoked');
      },
    });

    const deepWrappedType = {
      type: {
        render: {
          type: {
            displayName: 'DeepFourLevelName',
          },
        },
      },
    };
    const tooDeepType = {
      type: {
        type: {
          type: {
            type: {
              displayName: 'FiveLevelsTooDeep',
            },
          },
        },
      },
    };

    const tooDeepFiber = {
      tag: 0,
      elementType: tooDeepType,
      type: tooDeepType,
      memoizedProps: {},
      child: null,
      sibling: null,
    };
    const deepFiber = {
      tag: 0,
      elementType: deepWrappedType,
      type: deepWrappedType,
      memoizedProps: propsWithGetter,
      child: null,
      sibling: tooDeepFiber,
    };

    globalThis.__REACT_DEVTOOLS_GLOBAL_HOOK__.onCommitFiberRoot(1, {
      current: { child: deepFiber },
    });

    assert.equal(getterInvoked, false);
    assert.equal(inspectorSnapshots.length, 1);
    const rows = inspectorSnapshots[0];
    assert.equal(rows.length, 1);
    assert.equal(rows[0].name, 'DeepFourLevelName');

    const preview = rows[0].props;
    assert.equal(Object.getPrototypeOf(preview), null);
    assert.equal(Object.keys(preview).length, 12);
    assert.equal('children' in preview, false);
    assert.equal('strokes' in preview, false);
    assert.equal('outline' in preview, false);
    assert.equal('dangerousGetter' in preview, false);
    assert.equal('p13' in preview, false);
    assert.equal(preview.flag, 'true');
    assert.equal(preview.count, '42');
    assert.equal(preview.empty, 'null');
    assert.equal(preview.longText, JSON.stringify('x'.repeat(128)));
    assert.equal(preview.handler, '[function]');
    assert.equal(preview.nested, '[object]');
  });
});
