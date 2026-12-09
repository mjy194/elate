// Only tools/eltviewer/bundle.mjs selects this JSX factory. Production React and the
// reconciler remain production builds; the compiler supplies a location for each JSX call.
import { jsx, jsxs, Fragment } from 'react/jsx-runtime';
import { linkSource } from './inspect_source.js';
export { Fragment };
export function jsxDEV(type, props, key, multiple, location) {
  return linkSource((multiple ? jsxs : jsx)(type, props, key), location);
}
