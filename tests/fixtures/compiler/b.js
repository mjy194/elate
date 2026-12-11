import { fromA } from './a.js';
export const own = 'b';
export function fromB() { return fromA() + ':' + own; }
globalThis.hoistedBeforeA = typeof fromA;
globalThis.init.push('b');
