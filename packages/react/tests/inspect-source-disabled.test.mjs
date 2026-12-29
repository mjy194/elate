import assert from 'node:assert/strict';
import { describe, it } from 'node:test';
import { Fragment as RuntimeFragment } from 'react/jsx-runtime';
import { linkSource, registerSource, sourceOf } from '../inspect_source.js';
import { Fragment, jsxDEV } from '../inspect_jsx_runtime.js';

describe('inspect_source & inspect_jsx_runtime (disabled at module load)', () => {
  it('treats registerSource and linkSource as no-ops when __elateInspector is absent', () => {
    assert.equal(globalThis.__elateInspector, undefined);

    registerSource('App.jsx', '<text>hi</text>');
    const element = { props: { id: 'a' } };
    const linked = linkSource(element, { fileName: 'App.jsx', lineNumber: 1, columnNumber: 2 });

    assert.equal(linked, element);
    assert.equal(sourceOf(element.props), undefined);
  });

  it('delegates jsxDEV to jsx and jsxs and re-exports Fragment', () => {
    assert.equal(Fragment, RuntimeFragment);

    const single = jsxDEV('text', { children: 'hello' }, 'k1', false, {
      fileName: 'App.jsx',
      lineNumber: 3,
      columnNumber: 4,
    });
    assert.equal(single.type, 'text');
    assert.equal(single.key, 'k1');
    assert.equal(single.props.children, 'hello');
    assert.equal(sourceOf(single.props), undefined);

    const multi = jsxDEV(
      'column',
      { children: [single, jsxDEV('text', { children: 'world' }, 'k2', false)] },
      'k-col',
      true,
      { fileName: 'App.jsx', lineNumber: 5, columnNumber: 2 },
    );
    assert.equal(multi.type, 'column');
    assert.equal(multi.key, 'k-col');
    assert.equal(Array.isArray(multi.props.children), true);
    assert.equal(multi.props.children.length, 2);
    assert.equal(sourceOf(multi.props), undefined);
  });
});
