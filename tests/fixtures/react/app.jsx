import { useState } from 'react';
import { render, setStyleSheet, loadStyleSheet, Window } from 'elate/react';

function Counter() {
  const [count, setCount] = useState(0);
  const children = [
    <text key="count">{count}</text>,
    <button key="inc" onClick={() => Promise.resolve().then(() => setCount(n => n + 1))}>+1</button>,
  ];
  // Reorder on alternating renders to verify that keyed nodes retain their native IDs.
  return <column padding={count < 2 ? 20 : 12} gap={8}>{count % 2 ? children.reverse() : children}</column>;
}

render(<Window title="Elate | React Counter" decorations={globalThis.elateDemoDecorations}>
  <Counter tone="normal" />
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

globalThis.renderNestedWindows = () => render(
  <Window title="Outer" mode="top_level">
    <column>
      <Window title="Inner" mode="embedded">
        <column>
          <text>Nested</text>
          <button onKeyDown={event => { globalThis.nestedKey = event.key; return true; }}>Action</button>
        </column>
      </Window>
      <Window title="Floating" mode="owned"><text>Owned declaration</text></Window>
    </column>
  </Window>
);
globalThis.updateNestedWindow = (title, mode) => render(
  <Window title="Outer" mode="top_level">
    <column>
      <Window title={title} mode={mode}><text>Nested</text></Window>
      <Window title="Floating" mode="owned"><text>Owned declaration</text></Window>
    </column>
  </Window>
);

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


globalThis.renderCssProbe = () => {
  setStyleSheet(`
    :root { --accent: #2468ac; --unit: 8px; }
    .header { gap: var(--unit); }
    .grow { flex-grow: 1; height: 24px; }
    .fixed { width: 78px; height: 24px; background-color: var(--accent); border-radius: 5px; border-width: 0px; }
  `);
  globalThis.darkCssProbe = () => loadStyleSheet(':root { --accent: #e7ab12; --unit: 12px; }', 'css-probe-dark.css');
  render(<row className="header">
    <text className="grow">Flexible title</text>
    <button className="fixed">Mode</button>
  </row>);
};
