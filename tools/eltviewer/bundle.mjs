import { createRequire } from 'node:module';
import { bundleOptions } from './bundle_options.mjs';

const [input, output, ...options] = process.argv.slice(2);
if (!input || !output || (options.length && !(options.length === 1 && options[0] === '--no-sources') &&
    !(options.length === 2 && options[0] === '--source-root'))) {
  console.error('Usage: node tools/eltviewer/bundle.mjs input.jsx output.js [--no-sources | --source-root PROJECT]');
  process.exit(2);
}

const require = createRequire(new URL('../../packages/react/package.json', import.meta.url));
const esbuild = require('esbuild');
await esbuild.build({
  ...await bundleOptions(esbuild, input, { sources: options[0] !== '--no-sources', sourceRoot: options[1] }),
  outfile: output,
});
