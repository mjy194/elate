import { createRequire } from 'node:module';
const require = createRequire(new URL('../../../packages/react/package.json', import.meta.url));
const esbuild = require('esbuild');
import { viewerSources } from '../../../tools/eltviewer/source_plugin.mjs';
import { fileURLToPath } from 'node:url';

const local = path => fileURLToPath(new URL(path, import.meta.url));
await esbuild.build({
  plugins: [await viewerSources(esbuild,local('.'))],
  entryPoints: [local('./app.jsx')],
  outfile: process.argv[2] ?? local('./dist/counter.js'),
  nodePaths: [local('../../../packages/react/node_modules')],
  bundle: true,
  jsx: 'automatic',
  platform: 'neutral',
  mainFields: ['module', 'main'],
  format: 'iife',
  define: { 'process.env.NODE_ENV': '"production"' },
  legalComments: 'inline',
});
