import assert from 'node:assert/strict';
import { describe, it } from 'node:test';
import { Fragment as RuntimeFragment } from 'react/jsx-runtime';

const registeredCalls = [];
const docIdsByPath = new Map([
  ['App.jsx', 7],
  ['Zero.jsx', 0],
  ['Negative.jsx', -3],
]);

globalThis.__elateInspector = {
  source(path, text) {
    registeredCalls.push({ path, text });
    return docIdsByPath.get(path) ?? 0;
  },
};

const { linkSource, registerSource, sourceOf } = await import('../inspect_source.js');
const { Fragment, jsxDEV } = await import('../inspect_jsx_runtime.js');

describe('inspect_source & inspect_jsx_runtime (enabled at module load)', () => {
  it('registers each path only once and ignores duplicate path registrations', () => {
    registerSource('App.jsx', 'const a = 1;');
    registerSource('App.jsx', 'const a = 2;');

    assert.deepEqual(registeredCalls, [{ path: 'App.jsx', text: 'const a = 1;' }]);
  });

  it('stores provenance in WeakMap for positive doc IDs without mutating props', () => {
    const props = { className: 'card' };
    const element = { props };
    const returned = linkSource(element, { fileName: 'App.jsx', lineNumber: 12, columnNumber: 5 });

    assert.equal(returned, element);
    assert.deepEqual(sourceOf(props), [7, 12, 5]);
    assert.deepEqual(Object.keys(props), ['className']);
    assert.equal(sourceOf({ className: 'card' }), undefined);
  });

  it('ignores non-positive document IDs, unregistered files, and missing locations', () => {
    registerSource('Zero.jsx', '');
    registerSource('Negative.jsx', '');

    const zeroEl = linkSource(
      { props: { id: 0 } },
      { fileName: 'Zero.jsx', lineNumber: 1, columnNumber: 1 },
    );
    const negEl = linkSource(
      { props: { id: -1 } },
      { fileName: 'Negative.jsx', lineNumber: 2, columnNumber: 2 },
    );
    const unknownEl = linkSource(
      { props: { id: 2 } },
      { fileName: 'Missing.jsx', lineNumber: 3, columnNumber: 3 },
    );
    const noLocEl = linkSource({ props: { id: 3 } }, undefined);

    assert.equal(sourceOf(zeroEl.props), undefined);
    assert.equal(sourceOf(negEl.props), undefined);
    assert.equal(sourceOf(unknownEl.props), undefined);
    assert.equal(sourceOf(noLocEl.props), undefined);
  });

  it('delegates jsxDEV to jsx (single) and jsxs (multiple) and links provenance', () => {
    assert.equal(Fragment, RuntimeFragment);

    const childA = jsxDEV('text', { children: 'A' }, 'a', false, {
      fileName: 'App.jsx',
      lineNumber: 20,
      columnNumber: 3,
    });
    const childB = jsxDEV('text', { children: 'B' }, 'b', false, {
      fileName: 'App.jsx',
      lineNumber: 21,
      columnNumber: 3,
    });
    const parent = jsxDEV('column', { children: [childA, childB] }, 'col', true, {
      fileName: 'App.jsx',
      lineNumber: 19,
      columnNumber: 1,
    });

    assert.equal(childA.type, 'text');
    assert.equal(childA.key, 'a');
    assert.deepEqual(sourceOf(childA.props), [7, 20, 3]);

    assert.equal(parent.type, 'column');
    assert.equal(parent.key, 'col');
    assert.equal(parent.props.children.length, 2);
    assert.deepEqual(sourceOf(parent.props), [7, 19, 1]);
  });
});
