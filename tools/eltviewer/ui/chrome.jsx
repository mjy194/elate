import {At, Titlebar} from './titlebar.jsx';
import {titleHeight} from './titlebar-layout.js';

// Position in workbench units, never in the simulated device's DPI space.
function ScaleControls({stage, scale, action}) {
  const width = 32, height = 86, margin = 12;
  let x = stage.right + margin;
  if (x + width > stage.width - margin) x = stage.left - margin - width;
  const y = stage.top + margin;
  if (x < margin || x + width > stage.width || y < titleHeight || y + height > stage.bottom) return null;
  const setScale = value => action('uiScale', Math.min(300, Math.max(50, value)));
  return <At box={{x,y,w:width,h:height}}>
    <column className="scale-controls">
      <button flat uiTag="scale-down" className="scale-button" onClick={()=>setScale(scale-25)}>−</button>
      <button flat uiTag="scale-reset" className="scale-button" onClick={()=>setScale(100)}>{scale+'%'}</button>
      <button flat uiTag="scale-up" className="scale-button" onClick={()=>setScale(scale+25)}>+</button>
    </column>
  </At>;
}

function StatusBar({model:m}) {
  const width = m.windowWidth - m.panelLeft;
  if ((!m.error && !m.building) || width <= 0 || m.windowHeight < titleHeight + 24) return null;
  const state = m.error ? 'error' : m.loaded ? 'ready' : 'waiting';
  return <At box={{x:m.panelLeft,y:m.windowHeight-24,w:width,h:24}}>
    <column className="status-bar">
      <view className="status-divider"/>
      <row className="status-row">
        <column className="status-indicator"><view className={'status-dot status-dot-'+state}/></column>
        <text uiTag="status-message" className={'status-label status-message status-'+state}>{m.status}</text>
        {width >= 240 && <text className="status-label status-hint">{m.pick?'Click a control   Esc Cancel':'F12 Elements'}</text>}
      </row>
    </column>
  </At>;
}

export function WorkbenchChrome({model, action, listen}) {
  return <stack>
    {model.stage && <ScaleControls stage={model.stage} scale={model.uiPercent} action={action}/>}
    <StatusBar model={model}/>
    <Titlebar model={model} action={action} listen={listen}/>
  </stack>;
}
