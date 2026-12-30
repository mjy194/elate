import Module from 'node:module';
import { runtimePaths, runtimeUrls } from './react-runtime-map.mjs';

if (typeof Module.registerHooks === 'function') {
  Module.registerHooks({
    resolve(specifier, context, nextResolve) {
      const target = runtimeUrls.get(specifier);
      if (target) {
        return { shortCircuit: true, url: target };
      }
      return nextResolve(specifier, context);
    },
  });
} else {
  Module.register('./react-runtime-hooks.mjs', import.meta.url);
  const originalResolveFilename = Module._resolveFilename;
  Module._resolveFilename = function resolveVendoredRuntime(request, parent, isMain, options) {
    const target = runtimePaths.get(request);
    if (target) {
      return target;
    }
    return originalResolveFilename.call(this, request, parent, isMain, options);
  };
}
