import { runtimeUrls } from './react-runtime-map.mjs';

export async function resolve(specifier, context, nextResolve) {
  const target = runtimeUrls.get(specifier);
  if (target) {
    return { shortCircuit: true, url: target };
  }
  return nextResolve(specifier, context);
}
