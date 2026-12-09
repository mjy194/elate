// Construction-site provenance is out of band: JSX props/user components are never mutated.
// React's pinned reconciler usually preserves the element props object on the committed Fiber.
// If a transform/clone does not preserve it we deliberately report no location.
const enabled = typeof globalThis.__elateInspector?.source === 'function';
const locations = enabled ? new WeakMap() : null;
const documents = enabled ? new Map() : null;
export function registerSource(path, text) {
  if (documents && !documents.has(path)) documents.set(path, globalThis.__elateInspector.source(path, text));
}
export function linkSource(element, location) {
  if (locations && location && documents.get(location.fileName) > 0)
    locations.set(element.props, [documents.get(location.fileName), location.lineNumber, location.columnNumber]);
  return element;
}
export function sourceOf(props) { return locations?.get(props); }
