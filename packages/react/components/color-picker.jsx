import { useImperativeHandle, useLayoutEffect, useRef, useState } from 'react';
import {canonical, format, parseColor, presets} from './picker-color.js';
import {eyedropper, formatSwitch} from './picker-symbols.js';
import css from './color-picker.css';

// Component stylesheet is a protected built-in sheet: application setStyleSheet()
// replacements do not discard it. Prefix every selector to keep it component-local.
globalThis.__elateReactHost?.loadStyleSheet(css, 'renderer/color-picker.css', true);
const space=h=><view style={{height:h}}/>;
const modes=['HEX','RGB','HSL'];
const hueStops='#FF0000 #FFFF00 #00FF00 #00FFFF #0000FF #FF00FF #FF0000';

function Palette({choose}) {
  return <column className="ep-palette">
    {[0,8,16].map(start=><row key={start} className="ep-cell-row">
      {presets.slice(start,start+8).map(c=><row key={c} style={{grow:1,height:16}}>
        <button flat className="ep-swatch" style={{backgroundColor:c}} onClick={()=>choose(c)}>{''}</button>
        <view style={{grow:1,height:1}}/>
      </row>)}
    </row>)}
  </column>;
}

// Mount one keyed component per edit. Only the consumer can supply a sampling capability.
// Preview/commit accept canonical #RRGGBB or #RRGGBBAA. Cancel leaves rollback to the caller.
export function ColorPicker({initialColor='#000000',initialFormat='HEX',onFormatChange=()=>{},onPresentation=()=>{},onPreview=()=>{},onCommit=()=>{},onCancel=()=>{},requestSample,ref}) {
  const [color,setColor]=useState(()=>parseColor(initialColor)||parseColor('#000000'));
  const [mode,setMode]=useState(()=>modes.includes(initialFormat)?initialFormat:'HEX'),[menu,setMenu]=useState(false);
  const [draft,setDraft]=useState(null),[edit,setEdit]=useState(true),[replace,setReplace]=useState(true);
  const [hint,setHint]=useState('');
  const alive=useRef(true), sample=useRef(null);
  useLayoutEffect(()=>{alive.current=true;return ()=>{alive.current=false;sample.current=null;};},[]);
  const label=draft??format(color,mode);
  const valid=draft===null?color:parseColor(draft,color.h,mode);
  const presented=useRef(null);
  function present(value,fmt){
    const text=format(value,fmt);
    if(presented.current!==text){presented.current=text;onPresentation(text);}
  }
  useLayoutEffect(()=>{present(color,mode);},[color,mode]);
  const update=(next)=>{
    setColor(next);setHint('');onPreview(canonical(next));
  };
  function take(next){
    if(!next || !alive.current) return;
    setMenu(false);setEdit(false);setReplace(true);setDraft(null);update(next);
  }
  function cancel(){
    if(!alive.current) return;
    alive.current=false;sample.current=null;onCancel();
  }
  function finish(){
    if(!alive.current) return false;
    if(!valid){setHint('颜色值格式不正确');return false;}
    present(valid,mode);alive.current=false;sample.current=null;onCommit(canonical(valid));return true;
  }
  function changeDraft(next){
    setDraft(next);setReplace(false);setHint('');
    const parsed=parseColor(next,color.h,mode);if(parsed)update(parsed);
  }
  function changeMode(next){
    setMenu(false);if(next!==mode)onFormatChange(next);setMode(next);setDraft(null);setReplace(true);setEdit(false);setHint('');
  }
  async function startSample(){
    if(!requestSample||sample.current)return;
    const token={};sample.current=token;setEdit(false);setMenu(false);setHint('单击取色 · Esc 取消');
    try{
      const result=await requestSample();
      if(!alive.current||sample.current!==token)return;
      const c=result&&parseColor(result,color.h);
      if(c)take(c);else setHint('');
    }catch{if(alive.current&&sample.current===token)setHint('屏幕取色不可用');}
    finally{if(sample.current===token)sample.current=null;}
  }
  function onKey(e){
    const k=e.key.toLowerCase();
    if(k==='escape'){if(menu)setMenu(false);else cancel();return true;}
    if(k==='tab'){setEdit(false);return false;}
    if(!edit)return false;
    if(e.ctrlKey&&k==='a'){setReplace(true);return true;}
    if(e.ctrlKey||e.altKey||e.metaKey)return false;
    if(k==='enter'){finish();return true;}
    if(k==='backspace'||k==='delete'){changeDraft(replace||k==='delete'?'':label.slice(0,-1));return true;}
    if(k.length===1 && (mode==='HEX'?/^[a-f0-9#]$/:/^[a-z0-9#(),.% /+-]$/).test(k)) {
      const next=(replace?'':label)+k;if(next.length<=80)changeDraft(next);return true;
    }
    return false;
  }
  const fieldKey=e=>{if(e.key==='Enter'){finish();return true;}return false;};
  useImperativeHandle(ref,()=>({confirm:finish,cancel}));
  const pure=canonical({...color,s:1,v:1,a:1}), solid=canonical({...color,a:1});
  return <column className="ep-picker" onKeyDown={onKey}>
    <gradientField className="ep-spectrum" axes={2} x={color.s} y={1-color.v} stops={'#FFFFFF '+pure} bottomColor="#000000"
      onKeyDown={fieldKey} onChange={({x,y})=>take({...color,s:x,v:1-y})}/>
    <row className="ep-controls"><view className="ep-control-side"/><column style={{grow:1,height:72}}>{space(8)}
      <row className="ep-tools">
        <column className="ep-eye-box">{space(2)}{requestSample&&<iconButton outline={eyedropper} className="ep-eye" onClick={startSample}/>}</column>
        <gradientField className="ep-preview" checkerSize={4} stops={canonical(color)}/>
        <column className="ep-tracks">{space(1)}
          <gradientField className="ep-hue" axes={1} x={color.h} stops={hueStops} onKeyDown={fieldKey} onChange={({x})=>take({...color,h:x})}/>
          {space(6)}
          <gradientField className="ep-alpha" axes={1} x={color.a} checkerSize={4} stops={'transparent '+solid}
            onKeyDown={fieldKey} onChange={({x})=>take({...color,a:x})}/>
        </column>
      </row>
      {space(8)}<row className="ep-value-row">
        <button flat className={valid?'ep-value':'ep-value ep-invalid'} onClick={()=>{setEdit(true);setReplace(true);setMenu(false);}}>{label}</button>
        <column className="ep-format-box">{space(1)}<iconButton outline={formatSwitch} className="ep-format"
          onClick={()=>{setEdit(false);setMenu(!menu);}}/></column>
      </row>
    </column><view className="ep-control-side"/></row>
    <stack className="ep-bottom">
      <column>
        <text className="ep-caption">{hint||(!valid?'颜色值格式不正确':mode)}</text>{space(8)}
        <view className="ep-divider"/><Palette choose={c=>take(parseColor(c,color.h))}/>
      </column>
      {menu&&<row className="ep-menu-row"><view style={{grow:1,height:1}}/>
        <column focusable className="ep-menu">{modes.map(m=><button key={m} flat className="ep-option" onClick={()=>changeMode(m)}>{'  '+m}</button>)}</column>
        <view style={{width:8,height:1}}/>
      </row>}
    </stack>
  </column>;
}
