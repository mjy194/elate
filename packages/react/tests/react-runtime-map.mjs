import { fileURLToPath } from 'node:url';

const runtimeRoot = new URL('../../../3rdparty/react-runtime/', import.meta.url);

export const runtimeUrls = new Map([
  ['react', new URL('react.js', runtimeRoot).href],
  ['react/jsx-runtime', new URL('jsx-runtime.js', runtimeRoot).href],
  ['react-reconciler', new URL('react-reconciler.js', runtimeRoot).href],
  ['react-reconciler/constants', new URL('reconciler-constants.js', runtimeRoot).href],
  ['scheduler', new URL('scheduler.js', runtimeRoot).href],
]);

export const runtimePaths = new Map(
  Array.from(runtimeUrls, ([specifier, url]) => [specifier, fileURLToPath(url)]),
);
