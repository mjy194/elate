import { fromB } from './b.js';
export let value = 2;
export const { own } = { own: 'a' };
export function receiver() { return this; }
export function mutate() { ++value; }
export function fromA() { return own; }
export function callCycle() { return fromB(); }
export default function() { return 'from default'; }
globalThis.init.push('a');
