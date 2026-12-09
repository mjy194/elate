import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { viewerSources } from './source_plugin.mjs';

const local = path => fileURLToPath(new URL(path, import.meta.url));

export async function bundleOptions(esbuild, input, { sources = true, sourceRoot } = {}) {
  return {
    plugins: sources ? [await viewerSources(esbuild, sourceRoot ?? dirname(resolve(input)))] : [],
    entryPoints: [resolve(input)],
    alias: {
      'elate/react/color-picker': local('../../packages/react/components/color-picker.jsx'),
      'elate/react': local('../../packages/react/react_adapter.js'),
      react: local('../../packages/react/node_modules/react'),
    },
    nodePaths: [local('../../packages/react/node_modules')],
    bundle: true,
    jsx: 'automatic',
    platform: 'neutral',
    mainFields: ['module', 'main'],
    format: 'iife',
    loader: { '.css': 'text' },
    define: { 'process.env.NODE_ENV': '"production"' },
    legalComments: 'inline',
  };
}
