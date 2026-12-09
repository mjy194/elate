import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

import { dirname, resolve } from 'node:path';
import { viewerSources } from './source_plugin.mjs';

const [input, output, ...options] = process.argv.slice(2);
if (!input || !output || (options.length && !(options.length === 1 && options[0] === '--no-sources') &&
    !(options.length === 2 && options[0] === '--source-root'))) {
  console.error('Usage: node tools/eltviewer/bundle.mjs input.jsx output.js [--no-sources | --source-root PROJECT]');
  process.exit(2);
}

const local = path => fileURLToPath(new URL(path, import.meta.url));
const require = createRequire(new URL('../../packages/react/package.json', import.meta.url));
const esbuild = require('esbuild');
await esbuild.build({
  plugins: options[0] === '--no-sources' ? [] : [await viewerSources(esbuild, options[1] ?? dirname(resolve(input)))],
  entryPoints: [input],
  outfile: output,
  alias: { 'elate/react/color-picker': local('../../packages/react/components/color-picker.jsx'), 'elate/react': local('../../packages/react/react_adapter.js') },
  nodePaths: [local('../../packages/react/node_modules')],
  bundle: true,
  jsx: 'automatic',
  platform: 'neutral',
  mainFields: ['module', 'main'],
  format: 'iife',
  loader: { '.css': 'text' },
  define: { 'process.env.NODE_ENV': '"production"' },
  legalComments: 'inline',
});
