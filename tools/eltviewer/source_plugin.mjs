import { readFile, realpath, stat } from 'node:fs/promises';
import { isAbsolute, relative, sep } from 'node:path';
import { fileURLToPath } from 'node:url';

const local = name => fileURLToPath(new URL('../../packages/react/' + name, import.meta.url));
const limit = 256 * 1024;

// This is a Viewer development build only. Snapshot real JSX/TSX sources inside the
// chosen project; do not embed node_modules, symlink escapes or files outside the root.
// Transform each module with a root-relative sourcefile so the output has no machine paths.
export async function viewerSources(esbuild, root) {
  const base = await realpath(root);
  return {
    name: 'elate-viewer-sources',
    setup(build) {
      build.onResolve({filter: /^elt-viewer-source-runtime\/jsx-dev-runtime$/},
        () => ({path: local('inspect_jsx_runtime.js')}));
      build.onResolve({filter: /^elt-viewer-source-registry$/},
        () => ({path: local('inspect_source.js')}));
      build.onLoad({filter: /\.(?:[jt]sx|css)$/i, namespace: 'file'}, async args => {
        const path = await realpath(args.path);
        const rel = relative(base, path);
        const parts = rel.split(sep);
        if (!rel || isAbsolute(rel) || parts.some(p => !p || p === '..' || p.startsWith('.') || p === 'node_modules') ||
            /[\\:\x00-\x1f\x7f]/.test(parts.join('/')) || (await stat(path)).size > limit) return;
        const name = parts.join('/');
        if (Buffer.byteLength(name) > 240) return;
        const text = await readFile(path, 'utf8');
        if (path.endsWith('.css')) return {loader:'js', contents:
          'import * as adapter from "elate/react";const text=' + JSON.stringify(text) +
          ';export default adapter.registerStyleSource?.(text,' + JSON.stringify(name) + ') ?? text;',
          watchFiles: [path],
        };
        const size = Buffer.byteLength(text);
        if (files.size >= 128 || sourceBytes + size > 4 * 1024 * 1024) return;
        sourceBytes += size;
        const result = await esbuild.transform(text, {
          loader: /\.tsx$/i.test(path) ? 'tsx' : 'jsx', sourcefile: name, jsx: 'automatic',
          jsxDev: true, jsxImportSource: 'elt-viewer-source-runtime', target: 'es2020', charset:'utf8',
        });
        // Intro must run before any top-level JSX. Do not reserve a user-visible identifier.
        // Use a separate virtual import in case the user's module already binds a similar name.
        const ref = 'elt-viewer-source-file:' + encodeURIComponent(name);
        files.set(ref, 'import {registerSource} from "elt-viewer-source-registry";registerSource(' +
                       JSON.stringify(name) + ',' + JSON.stringify(text) + ');');
        return {contents: 'import ' + JSON.stringify(ref) + ';\n' + result.code, loader:'js', warnings:result.warnings, watchFiles:[path]};
      });
      const files = new Map();
      let sourceBytes = 0;
      build.onStart(() => {
        files.clear();
        sourceBytes = 0;
      });
      build.onResolve({filter:/^elt-viewer-source-file:/}, args => files.has(args.path)
        ? {path:args.path,namespace:'elt-source'} : undefined);
      build.onLoad({filter:/.*/,namespace:'elt-source'}, args => ({contents:files.get(args.path), loader:'js'}));
    },
  };
}
