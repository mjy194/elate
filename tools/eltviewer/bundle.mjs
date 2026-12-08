import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const [input, output] = process.argv.slice(2);
if (!input || !output) {
  console.error('Usage: node tools/eltviewer/bundle.mjs input.jsx output.js');
  process.exit(2);
}

const local = path => fileURLToPath(new URL(path, import.meta.url));
const require = createRequire(new URL('../../packages/react/package.json', import.meta.url));
const { build } = require('esbuild');
await build({
  entryPoints: [input],
  outfile: output,
  alias: { 'elate/react': local('../../packages/react/react_adapter.js') },
  nodePaths: [local('../../packages/react/node_modules')],
  bundle: true,
  jsx: 'automatic',
  platform: 'neutral',
  mainFields: ['module', 'main'],
  format: 'iife',
  define: { 'process.env.NODE_ENV': '"production"' },
  legalComments: 'inline',
});
