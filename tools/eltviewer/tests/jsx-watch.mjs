import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { access, mkdtemp, mkdir, readFile, rename, rm, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { setTimeout } from 'node:timers/promises';
import { fileURLToPath } from 'node:url';

const root = await mkdtemp(join(tmpdir(), 'elate JSX 文件 '));
const source = join(root, 'entry 文件.jsx');
const childPath = join(root, 'Leaf.jsx');
const channel = join(root, 'channel');
const helper = fileURLToPath(new URL('../jsx_watch.mjs', import.meta.url));
const exitError = new Error('JSX builder stopped');
let child, exit, sequence = 0, fail;
const unexpectedExit = new Promise((_, reject) => { fail = reject; });
unexpectedExit.catch(() => {});

async function saved(text) {
  const edit = childPath + '.save';
  await writeFile(edit, text);
  await rename(edit, childPath);
}

async function result() {
  return Promise.race([unexpectedExit, (async () => {
    for (let attempt = 0; attempt < 250; ++attempt) {
      try {
        const packet = await readFile(join(channel, 'result'), 'utf8');
        const newline = packet.indexOf('\n');
        const [next, kind] = packet.slice(0, newline).split(' ');
        if (+next > sequence) {
          sequence = +next;
          return [kind, packet.slice(newline + 1)];
        }
      } catch (error) {
        if (!['ENOENT','EBUSY','EPERM'].includes(error.code)) throw error;
      }
      await setTimeout(35);
    }
    throw new Error('Timed out waiting for a new JSX build');
  })()]);
}

try {
  await mkdir(channel);
  await writeFile(join(root, 'package.json'), JSON.stringify({
    scripts: {prebuild: "node -e \"require('fs').writeFileSync('unexpected-build-script', 'ran')\""},
  }));
  await writeFile(source, "import { render } from 'elate/react';\nimport { Leaf } from './Leaf.jsx';\nrender(<Leaf />);\n");
  await saved("export function Leaf() { return <text>first-watch-label</text>; }\n");
  child = spawn(process.execPath, [helper, source, channel], { stdio: ['ignore','ignore','pipe'] });
  let stderr = '';
  child.stderr.setEncoding('utf8').on('data', chunk => { stderr += chunk; });
  child.once('error', fail);
  exit = once(child, 'exit').then(([code, signal]) => {
    fail(new Error(`${exitError.message}: ${code ?? signal}\n${stderr}`));
  });
  let [kind, message] = await result();
  assert.equal(kind, 'bundle');
  assert.match(message, /first-watch-label/);
  assert.match(message, /Leaf\.jsx/);

  await saved("export function Leaf() { return <text>second-watch-label</text>; }\n");
  [kind, message] = await result();
  assert.equal(kind, 'bundle');
  assert.match(message, /second-watch-label/);
  assert.doesNotMatch(message, /first-watch-label/);
  assert.match(message, /Leaf\.jsx/);

  await saved('export function Leaf() { return <text>syntax error; }');
  [kind, message] = await result();
  assert.equal(kind, 'error');
  assert.match(message, /Leaf\.jsx/);

  await saved("import './missing-elate-fixture.js'; export function Leaf() { return <text>bad import</text>; }");
  [kind, message] = await result();
  assert.equal(kind, 'error');
  assert.match(message, /missing-elate-fixture\.js/);

  await saved("export function Leaf() { return <text>recovered-watch-label</text>; }\n");
  [kind, message] = await result();
  assert.equal(kind, 'bundle');
  assert.match(message, /recovered-watch-label/);
  await writeFile(join(channel, 'rebuild'), '');
  [kind, message] = await result();
  assert.equal(kind, 'bundle');
  assert.match(message, /recovered-watch-label/);
  await assert.rejects(access(join(root, 'unexpected-build-script')), { code: 'ENOENT' });
  console.log('initial JSX, atomic dependency edit, metadata, errors, and recovery in one watcher');
} finally {
  if (child?.exitCode === null && child.signalCode === null) child.kill();
  if (exit) await exit;
  await rm(root, {recursive:true, force:true});
}
