import assert from 'node:assert/strict';
import { parseStyleSheet } from '../../../packages/react/style_sheet.js';

const styles = parseStyleSheet(`
  :root { --accent: #0037B0; }
  [data-theme="away"] { --accent: #B4C6FF; }
  .title { font-family: "Space Grotesk"; font-weight: 600; }
  .code { font-family: 'Space Mono'; font-weight: normal; }
  .active { font-family: Ubuntu; font-weight: 500; -elate-hover-border-color: var(--accent); }
  .legacy { font-weight: bold; }
`);
assert.deepEqual(styles.resolve('title', ''), { fontFamily: 'Space Grotesk', fontWeight: 600 });
assert.deepEqual(styles.resolve('title code', ''), { fontFamily: 'Space Mono', fontWeight: 400 });
assert.deepEqual(styles.resolve('active', 'away'), { fontFamily: 'Ubuntu', fontWeight: 500, hoverBorderColor: '#B4C6FF' });
assert.deepEqual(styles.resolve('legacy', ''), { fontWeight: 700 });
const card = parseStyleSheet('.card { box-sizing: border-box; border-width: 1px; padding: 16px; }');
assert.deepEqual(card.resolve('card'), {boxSizing: 'border-box', borderWidth: 1, padding: 16});
assert.throws(() => parseStyleSheet('.card { box-sizing: content-box; }'), TypeError);
for (const invalid of ['font-family: "Unknown"', 'font-weight: 450', '-elate-hover-border-color: maize'])
  assert.throws(() => parseStyleSheet(`.bad { ${invalid}; }`), TypeError);

const alpha = parseStyleSheet(':root { --tint: #f008; } .x { color: var(--tint); background-color: #12345600; }');
assert.deepEqual(alpha.resolve('x', ''), { color: '#f008', backgroundColor: '#12345600' });
for (const value of ['#12345', '#1234567', '#1234567G']) {
  assert.throws(() => parseStyleSheet(`.x { color: ${value}; }`), TypeError);
}

const themedEdges=parseStyleSheet(':root { --t: 2px; --pair: 5px var(--t); } [data-theme="dark"] { --t: 7px; } .x {padding:var(--t) var(--pair) var(--unknown, 9px)}');
assert.deepEqual(themedEdges.resolve('x','dark'),{padding:'7 5 7 9'});
assert.throws(()=>parseStyleSheet(':root{--a:2 var(--b);--b:var(--a)}.x{padding:var(--a)}'));
assert.throws(()=>parseStyleSheet(':root{--a:2}.x{padding:var(--a)3px}'));
const box = css => parseStyleSheet('.x {'+css+'}').resolve('x');
assert.deepEqual(box('margin: 1px 2dp; padding: 3 4 5; padding-left: 6px'),{margin:'1 2 1 2',padding:'3 4 5 6'});
assert.deepEqual(box('margin-left: 8px; margin: 2; margin-top:4; margin: 6'),{margin:6});
assert.deepEqual(box('padding-right: 12px'),{padding:'0 12 0 0'});
for (const str of ['margin:auto','margin:-2px','margin:1px 2%','padding-left:1 2','padding:0 0 0 0 0','margin:32768','padding:2.1dp'])
  assert.throws(()=>box(str));
