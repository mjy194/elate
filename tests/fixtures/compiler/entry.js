import './setup.js';
import fn, { value as live, mutate, receiver, own as first, callCycle as cycle } from './a.js';
import { own as second } from './b.js';
import * as api from './public.js';

const own = 'entry';
class LocalScope {
  static {
    var live = 'class-local';
    if (live !== 'class-local') throw new Error('class static var scope changed');
  }
}
const shadow = (live) => live;
const topThis = this;
if (live !== 2 || api.renamed !== 2 || api.alias.value !== 2 || fn() !== 'from default' || fn.name !== 'default' ||
    first !== 'a' || second !== 'b' || own !== 'entry' || topThis !== undefined ||
    shadow('shadow') !== 'shadow' || receiver() !== undefined || (receiver)() !== undefined ||
    receiver`x` !== undefined || receiver?.() !== undefined || cycle() !== 'a:b' || globalThis.init.join('') !== 'ba' || globalThis.hoistedBeforeA !== 'function') {
  throw new Error('module initialization, scope, alias or cycle failed');
}
mutate();
if (live !== 3 || api.renamed !== 3 || api.alias.value !== 3) {
  throw new Error('mutated exports did not remain live');
}
globalThis.nativeBundleProof = 'live,cycle,scope,alias,shadow';
