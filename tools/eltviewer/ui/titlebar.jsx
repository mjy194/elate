import {useLayoutEffect, useState} from 'react';
import {arrangeTitlebar, dpiLabels, dpiShort, titleHeight, widths} from './titlebar-layout.js';
import {titleSymbols} from './titlebar-symbols.js';

const c = {paper:'#ffffff', chrome:'#f3f2fe', raised:'#ededf9', line:'#c4c5d7', ink:'#1a1b23',
  muted:'#434655', accent:'#0037b0', choice:'#c9e6ff', disabled:'#747686', close:'#ffdad6', closeText:'#93000a'};
const code = {fontFamily:'Space Mono', fontSize:11, textAlign:'left'};
const label = {fontFamily:'Ubuntu', fontSize:11, fontWeight:500};
const headline = {fontFamily:'Space Grotesk', fontSize:15, fontWeight:600, textAlign:'left'};
const sizeOf = ({w,h}) => ({width:w, height:h});
const inside = b => b && b.x >= 0 && b.w > 0 && b.h > 0;
const fill = (b, color, radius=0, borderWidth=0) => ({...sizeOf(b), backgroundColor:color,
  borderRadius:radius, borderWidth, borderColor:c.line});

// In a stack, unpainted positioning rows accept no pointer input. Only the actual
// JSX buttons are hit targets. Labels cannot steal hits from the DPI select below.
function At({box, children}) {
  if (!inside(box)) return null;
  const {x,y,w,h} = box;
  return <row style={{width:x+w, height:y+h}}>
    {x > 0 && <view style={{width:x,height:1}}/>}
    <column style={{width:w,height:y+h}}>
      {y > 0 && <view style={{height:y}}/>}{children}
    </column>
  </row>;
}

function Text({box, children, style=code, color=c.muted}) {
  return inside(box) && <At box={box}><text style={{...sizeOf(box),...style,color}}>{children}</text></At>;
}

function WindowButton({box, name, outline, size=16, active, disabled, danger, action}) {
  if (!inside(box)) return null;
  const over = active === name && !disabled;
  const color = disabled ? c.disabled : over && danger ? c.closeText
    : over && (name === 'open' || name === 'reload') ? c.ink : c.muted;
  return <At box={box}><iconButton uiTag={name} disabled={disabled} outline={outline} onClick={()=>action(name)}
    style={{...sizeOf(box),fontSize:size,color,borderRadius:2,backgroundColor:over?(danger?c.close:c.raised):c.paper}}/></At>;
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
  const presetStyle = i => i===widths.length-1 ? label : code;
  const plate = (b,col,r=0,line=0,tag) => inside(b) && <At box={b}><view uiTag={tag} style={fill(b,col,r,line)}/></At>;
  const size = {width:m.windowWidth,height:titleHeight};
  const control = g.dpi;
  const dpiPrefix = control && control.w>=70;
  const valueX = control && control.x + 9 + (dpiPrefix ? m.dpi+6 : 0);
  return <stack style={{width:m.windowWidth,height:Math.max(titleHeight,menu!==null && g.menu?g.menu.y+g.menu.h:0)}}>
    <column style={size}><view style={{height:titleHeight-1,backgroundColor:c.paper}}/><view style={{height:1,backgroundColor:c.line}}/></column>
    {inside(g.logo) && <At box={g.logo}><stack style={sizeOf(g.logo)}>
      <icon outline={titleSymbols.brand_badge} style={{...sizeOf(g.logo),color:c.accent}}/>
      <icon outline={titleSymbols.brand_mark} style={{...sizeOf(g.logo),color:c.paper}}/>
    </stack></At>}
    <Text box={g.brand} color={c.ink} style={headline}>Elate Viewer</Text>
    <Text box={g.dash}>—</Text><Text box={g.name}>{g.visibleName}</Text>
    {plate(g.fileDivider,c.line)}
    <WindowButton name="open" box={g.open} outline={titleSymbols.folder_open} active={active} action={command}/>
    <WindowButton name="reload" box={g.reload} outline={titleSymbols.refresh} active={active} action={command}/>
    {inside(g.drag) && <At box={g.drag}><view uiTag="title-drag" style={sizeOf(g.drag)}/></At>}
    {inside(control) && <At box={control}><button flat uiTag="title-dpi" onClick={show}
      onKeyDown={e=>{
        if(menu!==null)return navigate(e.key);
        if(e.key==='ArrowDown'||e.key==='ArrowUp'||e.key==='Home'||e.key==='End')return show();
        return false;
      }} style={{...fill(control,c.chrome,4,1),borderColor:dpiFocus?c.accent:c.line}}>{''}</button></At>}
    {dpiPrefix && <Text box={{x:control.x+9,y:control.y,w:m.dpi,h:control.h}}>DPI</Text>}
    {control && <Text color={c.ink} box={{x:valueX,y:control.y,w:Math.max(0,control.x+control.w-(g.compact?2:18)-valueX),h:control.h}}>
      {g.compact?dpiShort[m.dpiIndex]:dpiLabels[m.dpiIndex]}</Text>}
    {control && !g.compact && <At box={{x:control.x+control.w-33,y:14,w:16,h:16}}>
      <icon outline={titleSymbols.select_arrow} style={{width:16,height:16,color:'#6b7280'}}/></At>}
    {g.compact ? inside(g.group) && <At box={g.group}><button flat uiTag="preset-cycle" style={{...fill(g.group,c.paper,4,1),
      ...presetStyle(m.widthIndex),textAlign:'center',color:c.ink}} onClick={()=>preset((m.widthIndex+1)%widths.length)}>{widths[m.widthIndex]}</button></At>
      : <>{plate(g.group,c.chrome,4,1)}{g.presets.map((b,i)=><At key={i} box={b}><button flat uiTag={'preset-'+i}
        style={{...fill(b,i===m.widthIndex?c.paper:'transparent',2,i===m.widthIndex?1:0),...presetStyle(i),textAlign:'center',
          color:i===m.widthIndex||active==='preset-'+i?c.ink:c.muted}} onClick={()=>preset(i)}>{widths[i]}</button></At>)}</>}
    {plate(g.divider,c.line)}
    <WindowButton name="minimize" box={g.windows[0]} outline={titleSymbols.remove} active={active} disabled={!m.minimize} action={command}/>
    <WindowButton name="maximize" box={g.windows[1]} outline={m.maximized?titleSymbols.filter_none:titleSymbols.crop_square}
      size={14} active={active} disabled={!m.maximize} action={command}/>
    <WindowButton name="close" box={g.windows[2]} outline={titleSymbols.close} active={active} danger action={command}/>
    {menu!==null && g.menu && <At box={g.menu}><stack uiTag="title-menu" style={sizeOf(g.menu)}>
      <view style={fill(g.menu,c.paper,0,1)}/>
      <row style={sizeOf(g.menu)}><view style={{width:1,height:1}}/><column style={{width:g.menu.w-2,height:g.menu.h}}>
        {dpiLabels.map((name,i)=><button key={name} flat uiTag={'dpi-'+i} style={{height:24,...code,color:c.ink,
          backgroundColor:menu===i?c.choice:'transparent'}} onClick={()=>pick(i)}>{' '+name}</button>)}
      </column></row>
    </stack></At>}
  </stack>;
}

