import {useLayoutEffect, useState} from 'react';
import {arrangeTitlebar, dpiLabels, dpiShort, titleHeight, widths} from './titlebar-layout.js';
import {titleSymbols} from './titlebar-symbols.js';

const sizeOf = ({w,h}) => ({width:w, height:h});
const inside = b => b && b.x >= 0 && b.w > 0 && b.h > 0;

// In a stack, unpainted positioning rows accept no pointer input. Only the actual
// JSX buttons are hit targets. Labels cannot steal hits from the DPI select below.
export function At({box, children}) {
  if (!inside(box)) return null;
  const {x,y,w,h} = box;
  return <row style={{width:x+w, height:y+h}}>
    {x > 0 && <view style={{width:x,height:1}}/>}
    <column style={{width:w,height:y+h}}>
      {y > 0 && <view style={{height:y}}/>}{children}
    </column>
  </row>;
}

function Text({box, children, className='title-text'}) {
  return inside(box) && <At box={box}><text className={className} style={sizeOf(box)}>{children}</text></At>;
}

function WindowButton({box, name, outline, active, disabled, action}) {
  if (!inside(box)) return null;
  const state = disabled ? 'title-disabled' : active !== name ? '' : name === 'close' ? 'title-close-hot'
    : name === 'open' || name === 'reload' ? 'title-action-hot' : 'title-hot';
  return <At box={box}><iconButton uiTag={name} disabled={disabled} outline={outline} onClick={()=>action(name)}
    className={'title-button title-'+name+' '+state} style={sizeOf(box)}/></At>;
}

// An embeddable, controlled title bar. It needs measured text and ordinary callbacks,
// not a Window handle. Popup navigation and all visible tool controls live here.
export function Titlebar({model:m, action=()=>{}, listen}) {
  const [menu,setMenu] = useState(null), [hot,setHot] = useState(''), [dpiFocus,setDpiFocus] = useState(false);
  const g = arrangeTitlebar(m);
  function show() {
    if (!g.menu) return false;
    setMenu(m.dpiIndex); setDpiFocus(true); action('menu','1'); return true;
  }
  function dismiss(clearFocus=false) {
    if (menu !== null) { setMenu(null); action('menu','0'); }
    if (clearFocus) setDpiFocus(false);
  }
  function pick(i) { dismiss(); setDpiFocus(true); action('dpi',String(i)); }
  function navigate(key) {
    if (menu === null) return false;
    switch (key) {
      case 'ArrowUp': setMenu(Math.max(0,menu-1)); break;
      case 'ArrowDown': setMenu(Math.min(dpiLabels.length-1,menu+1)); break;
      case 'Home': setMenu(0); break;
      case 'End': setMenu(dpiLabels.length-1); break;
      case 'Enter': case ' ': pick(menu); break;
      case 'Escape': dismiss(); break;
      case 'Tab': dismiss(true); return false;
      default: return false;
    }
    return true;
  }
  useLayoutEffect(()=>listen?.((name,arg)=>{
    if (name==='open-dpi') return show();
    if (name==='menu-key') return navigate(arg);
    if (name==='outside' || name==='blur') { dismiss(true); setHot(''); return true; }
    if (name==='hover') { setHot(arg); return true; }
    return false;
  }),[listen,menu,m.dpiIndex,Boolean(g.dpi)]);
  useLayoutEffect(()=>{if(!g.dpi && menu!==null)dismiss(true);},[Boolean(g.dpi),menu]);
  const active = menu===null ? hot : '';
  const command = name=>{dismiss(true);action(name);};
  const preset = i=>{dismiss(true);action('width',String(i));};
  const presetClass = i => i===widths.length-1 ? ' title-auto' : '';
  const plate = (b,className) => inside(b) && <At box={b}><view className={className} style={sizeOf(b)}/></At>;
  const size = {width:m.windowWidth,height:titleHeight};
  const control = g.dpi;
  const dpiPrefix = control && control.w>=70;
  const valueX = control && control.x + 9 + (dpiPrefix ? m.dpi+6 : 0);
  return <stack style={{width:m.windowWidth,height:Math.max(titleHeight,menu!==null && g.menu?g.menu.y+g.menu.h:0)}}>
    <column style={size}><view className="title-paper" style={{height:titleHeight-1}}/><view className="title-line"/></column>
    {inside(g.logo) && <At box={g.logo}><stack style={sizeOf(g.logo)}>
      <icon outline={titleSymbols.brand_badge} className="title-badge" style={sizeOf(g.logo)}/>
      <icon outline={titleSymbols.brand_mark} className="title-mark" style={sizeOf(g.logo)}/>
    </stack></At>}
    <Text box={g.brand} className="title-brand">Elate Viewer</Text>
    <Text box={g.dash}>—</Text><Text box={g.name}>{g.visibleName}</Text>
    {plate(g.fileDivider,'title-divider')}
    <WindowButton name="open" box={g.open} outline={titleSymbols.folder_open} active={active} action={command}/>
    <WindowButton name="reload" box={g.reload} outline={titleSymbols.refresh} active={active} action={command}/>
    {inside(g.drag) && <At box={g.drag}><view uiTag="title-drag" style={sizeOf(g.drag)}/></At>}
    {inside(control) && <At box={control}><button flat uiTag="title-dpi" onClick={show}
      onKeyDown={e=>{
        if(menu!==null)return navigate(e.key);
        if(e.key==='ArrowDown'||e.key==='ArrowUp'||e.key==='Home'||e.key==='End')return show();
        return false;
      }} className={dpiFocus?'title-control title-focus':'title-control'} style={sizeOf(control)}>{''}</button></At>}
    {dpiPrefix && <Text box={{x:control.x+9,y:control.y,w:m.dpi,h:control.h}}>DPI</Text>}
    {control && <Text className="title-value" box={{x:valueX,y:control.y,w:Math.max(0,control.x+control.w-(g.compact?2:18)-valueX),h:control.h}}>
      {g.compact?dpiShort[m.dpiIndex]:dpiLabels[m.dpiIndex]}</Text>}
    {control && !g.compact && <At box={{x:control.x+control.w-33,y:14,w:16,h:16}}>
      <icon outline={titleSymbols.select_arrow} className="title-arrow"/></At>}
    {g.compact ? inside(g.group) && <At box={g.group}><button flat uiTag="preset-cycle" style={sizeOf(g.group)}
      className={'title-cycle'+presetClass(m.widthIndex)} onClick={()=>preset((m.widthIndex+1)%widths.length)}>{widths[m.widthIndex]}</button></At>
      : <>{plate(g.group,'title-control')}{g.presets.map((b,i)=><At key={i} box={b}><button flat uiTag={'preset-'+i}
        className={'title-preset'+presetClass(i)+(i===m.widthIndex?' title-selected':active==='preset-'+i?' title-preset-hot':'')}
        style={sizeOf(b)} onClick={()=>preset(i)}>{widths[i]}</button></At>)}</>}
    {plate(g.divider,'title-divider')}
    <WindowButton name="minimize" box={g.windows[0]} outline={titleSymbols.remove} active={active} disabled={!m.minimize} action={command}/>
    <WindowButton name="maximize" box={g.windows[1]} outline={m.maximized?titleSymbols.filter_none:titleSymbols.crop_square}
      active={active} disabled={!m.maximize} action={command}/>
    <WindowButton name="close" box={g.windows[2]} outline={titleSymbols.close} active={active} action={command}/>
    {menu!==null && g.menu && <At box={g.menu}><stack uiTag="title-menu" style={sizeOf(g.menu)}>
      <view className="title-menu" style={sizeOf(g.menu)}/>
      <row style={sizeOf(g.menu)}><view className="title-inset"/><column style={{width:g.menu.w-2,height:g.menu.h}}>
        {dpiLabels.map((name,i)=><button key={name} flat uiTag={'dpi-'+i}
          className={menu===i?'title-option title-current':'title-option'} onClick={()=>pick(i)}>{' '+name}</button>)}
      </column></row>
    </stack></At>}
  </stack>;
}
