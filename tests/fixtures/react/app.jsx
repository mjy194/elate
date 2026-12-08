import { useState } from 'react';
import { render, Window } from '../../../packages/react/react_adapter.js';

function Counter() {
  const [count, setCount] = useState(0);
  const children = [
    <text key="count">{count}</text>,
    <button key="inc" onClick={() => Promise.resolve().then(() => setCount(n => n + 1))}>+1</button>,
  ];
  // Reorder on alternating renders to verify that keyed nodes retain their native IDs.
  return <column padding={20} gap={8}>{count % 2 ? children.reverse() : children}</column>;
}

render(<Window title="Elate | React Counter" decorations={globalThis.elateDemoDecorations}>
  <Counter />
</Window>);
globalThis.unmountCounter = () => render(null);
