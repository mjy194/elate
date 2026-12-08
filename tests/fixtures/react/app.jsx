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

function LayoutControls() {
  const [value, setValue] = useState(0.6);
  const [columns, setColumns] = useState(2);
  globalThis.changeColumns = setColumns;
  return <column padding={10} gap={6}>
    <row gap={10}><button>Left</button><button>Right</button></row>
    <grid columns={columns} gap={8}><text>A</text><text>B</text><text>C</text></grid>
    <slider value={value} onChange={next => { globalThis.sliderChanges++; setValue(next); }} />
    <text>{Math.round(value * 100)}</text>
  </column>;
}
globalThis.renderLayoutControls = () => {
  globalThis.sliderChanges = 0;
  render(<Window><LayoutControls /></Window>);
};

function SliderReview() {
  const [value, setValue] = useState(0.6);
  const [mode, setMode] = useState('reject');
  const [disabled, setDisabled] = useState(false);
  globalThis.sliderReviewMode = setMode;
  globalThis.sliderReviewValue = setValue;
  globalThis.sliderReviewDisabled = setDisabled;
  return <column disabled={disabled}>
    <slider value={mode === 'native' ? undefined : value} onChange={next => {
      globalThis.sliderReviewEvents.push(next);
      if (mode === 'clamp') setValue(Math.min(0.7, next));
    }} />
    <text>{Math.round(value * 100)}</text>
  </column>;
}
globalThis.renderSliderReview = () => {
  globalThis.sliderReviewEvents = [];
  render(<Window><SliderReview /></Window>);
};
