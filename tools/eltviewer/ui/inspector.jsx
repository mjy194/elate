import {DeclarationToggle,DeclarationFocus} from './declaration-toggle.jsx';
import {useEffect,useRef,useState} from 'react';

const ink='#1A1B23', muted='#434655', dim='#747686', accent='#0037B0', rule='#5C1900', line='#C4C5D7', faint='#EDEDF9',
  chrome='#F3F2FE', paper='#FFFFFF', changed='#FFF1D4', amber='#984A04', select='#C9E6FF';
const mono={fontFamily:'Space Mono',fontSize:11,color:ink,textAlign:'left'};
const font={fontFamily:'Space Grotesk',fontWeight:600,fontSize:12,color:muted};
const txt=(more={})=>({...mono,height:24,...more});
function Label({children,style}){return <text style={txt(style)}>{String(children??'')}</text>;}
function Btn({children,onClick,style,tag}){return <button flat uiTag={tag} style={txt({textAlign:'center',backgroundColor:paper,...style})} onClick={onClick}>{String(children??'')}</button>;}
const pad=(width)=> <view style={{width,height:1}}/>;
const space=height=><view style={{height}}/>;
const divider= <view style={{height:1,backgroundColor:line}}/>;

export function InspectorTabs({tab,onTab}){
  return <column style={{height:35,backgroundColor:chrome}}>
    <row style={{height:34,backgroundColor:chrome}}>{['Styles','Computed'].map((name,i)=>
      <column key={name} style={{width:i?90:66,height:34,backgroundColor:chrome}}>
        <Btn tag={'tab-'+name} onClick={()=>onTab(name)} style={{...font,color:tab===name?accent:muted,height:32,backgroundColor:chrome}}>{name}</Btn>
        <view style={{height:2,backgroundColor:tab===name?accent:chrome}}/>
      </column>)}<view style={{grow:1,height:1}}/></row>{divider}
  </column>;
}

const side=(outer,inner)=>[inner[1]-outer[1],outer[2]-inner[2],outer[3]-inner[3],inner[0]-outer[0]];
const sides=v=>v.every(x=>x===v[0])?String(v[0]):v.join(' / ');
const extent=rect=>(rect[2]-rect[0])+' × '+(rect[3]-rect[1]);
function Band({label,number,color,children}){
  return <column padding={5} style={{backgroundColor:color}}>
    <row style={{height:19}}><Label style={{grow:1,height:18,fontSize:10}}>{label}</Label>
      <Label style={{grow:1,height:18,textAlign:'right',fontSize:10}}>{number}</Label></row>{children}
  </column>;
}
export function BoxModel({box}){
  return <column uiTag="box-model">
    <Label style={{...font,height:25}}>Box Model</Label>
    {!box?<Label style={{color:dim}}>No single native layout box.</Label>:
    <Band label="margin" number={box.marginBox?sides(side(box.marginBox,box.outer)):'n/a'} color="#F9CC9D">
      <Band label="border" number={sides(side(box.outer,box.paddingBox))} color="#F7E5AA">
        <Band label="padding" number={sides(side(box.paddingBox,box.content))} color="#C3D08B">
          <Label style={{height:24,textAlign:'center',backgroundColor:'#8CB6C0'}}>{extent(box.content)}</Label>
        </Band>
      </Band>
    </Band>}
  </column>;
}

export function Computed({model}){
  return <column>{space(7)}{model.computed.map(([name,value])=><column key={name}>
    <row style={{height:23}}><Label style={{grow:1,height:23,color:muted}}>{name}</Label>
      <Label style={{grow:1,height:23,textAlign:'right',color:name==='Layout Pass'?'#15803D':name==='C++ Render Node'?accent:ink}}>{value}</Label></row>
    <view style={{height:1,backgroundColor:faint}}/></column>)}{space(10)}<BoxModel box={model.box}/></column>;
}

function sourceList(model) {
  try {
    const all=JSON.parse(model.sources||'[]');
    return Array.isArray(all)?all.filter(x=>x&&typeof x.property==='string'&&typeof x.key==='string'&&typeof x.origin==='string'&&typeof x.raw==='string'): [];
  }catch{return [];}
}

export function declarationLayout(width, name, value, hasSwatch) {
  // The 11dp Space Mono design has a 7dp Latin advance. Bound long strings
  // before allocating tracks so resizing never pushes the checkbox out of reach.
  const extent = text => {
    let units = 0;
    for (const c of text) {
      units += c.codePointAt(0) < 128 ? 7 : 11;
      if (units >= width) break;
    }
    return units;
  };
  const fixed = 12+14+6+6+7+4+(hasSwatch?20:0)+6+14+4;
  const room = Math.max(0,width-fixed);
  const wantedName = extent(name);
  const minimumName = Math.min(wantedName,56,Math.floor(room/2));
  const valueWidth = Math.min(extent(value),room-minimumName);
  return {nameWidth:Math.min(wantedName,room-valueWidth),valueWidth};
}

// Row content is boxed on the 16dp type line (at y=2) or the 14dp control
// line (at y=3). Both share the centerline of the 20dp visual row.
function DeclarationSlot({width, inset, children}) {
  return width>0 && <column style={{width,height:20}}>{space(inset)}{children}</column>;
}
function DeclarationField({width,tag,style,label,strike,onClick}) {
  if (width<=0) return null;
  return <DeclarationSlot width={width} inset={2}>
    <stack style={{width,height:16}}>
      <Btn tag={tag} style={{...style,width,height:16}} onClick={onClick}>{label}</Btn>
      {strike&&<column style={{width,height:16}}>{space(8)}<view style={{height:1,backgroundColor:style.color}}/></column>}
    </stack>
  </DeclarationSlot>;
}

export function Declaration({row,width,hovered,editing,onEdit,onPick,onToggle,onDelete}){
  const [details,show]=useState(false);
  const p=row.prop, hidden=row.state==='disabled', loses=hidden||row.state==='overridden';
  const fg=hidden?'#8D8D91':row.changed?amber:loses?muted:ink;
  const labelFg=hidden?'#BF9280':loses?dim:'#7F2500';
  const value=String(editing??(row.changed||row.effective?p.label:row.raw));
  const color=p.kind==='color' ? row.effective?p.value:typeof row.resolved==='string'?row.resolved:null : null;
  const {nameWidth,valueWidth}=declarationLayout(width,row.name,value,Boolean(color));
  const bg=hovered?(hidden?'#F9F8FF':chrome):paper;
  return <column>
    <row style={{height:20}}>{pad(8)}<row uiTag={'declaration-'+row.key} style={{grow:1,height:20,backgroundColor:bg,borderRadius:2}}>
      {pad(4)}
      {row.toggle?<DeclarationSlot width={14} inset={3}>
        <DeclarationToggle backdrop={bg} checked={!hidden} tag={'toggle-'+row.key} onChange={onToggle}/>
      </DeclarationSlot>:pad(14)}
      {pad(6)}
      <DeclarationField width={nameWidth} tag={'name-'+row.key} label={row.name} strike={hidden}
        onClick={()=>show(!details)} style={{textAlign:'left',backgroundColor:bg,color:labelFg}}/>
      {pad(6)}<DeclarationSlot width={7} inset={2}>
        <Label style={{width:7,height:16,color:hidden?'#A1A2AA':muted}}>:</Label>
      </DeclarationSlot>
      {pad(4)}<view style={{grow:1,height:1}}/>
      {color&&<><DeclarationSlot width={14} inset={3}><button flat uiTag={'swatch-'+row.key}
        style={{height:14,width:14,borderWidth:1,borderColor:line,borderRadius:2,backgroundColor:color}} onClick={onPick}>{''}</button></DeclarationSlot>{pad(6)}</>}
      <DeclarationField width={valueWidth} tag={'value-'+row.key} label={value} strike={hidden&&editing===undefined}
        onClick={onEdit} style={{textAlign:'right',color:fg,backgroundColor:editing!==undefined?select:row.changed?changed:bg}}/>
      {pad(6)}
      {row.remove?<DeclarationSlot width={14} inset={3}><Btn tag={'delete-'+row.key} style={{width:14,height:14,color:dim,backgroundColor:bg}} onClick={onDelete}>×</Btn></DeclarationSlot>:pad(14)}
      {pad(4)}
    </row></row>
    {details&&<column style={{backgroundColor:chrome}}>
      <Label style={{height:20,color:accent}}>{row.state+' · '+(row.file?row.file+':'+row.line:row.key)}</Label>
      <Label style={{height:20,color:rule}}>{String(row.raw??row.prop.value)+' → '+(row.effective?row.prop.value:String(row.resolved??row.raw))}</Label>
    </column>}
  </column>;
}


function typeKey(e,text,replace){
  if(e.ctrlKey||e.altKey||e.metaKey)return;
  if(e.key==='Backspace')return replace?'':text.slice(0,-1);
  if(e.key==='Delete')return '';
  if(e.key.length===1 && text.length<160)return (replace?'':text)+e.key;
}
export function Styles({model,send}){
  const [edit,setEdit]=useState(null),[form,setForm]=useState(null);
  const ack=useRef(model.ack);
  useEffect(()=>{if(model.ack!==ack.current){setEdit(null);setForm(null);ack.current=model.ack;}},[model.ack]);
  const props=new Map(model.props.map(p=>[p.name,p]));
  const sources=sourceList(model), reported=new Set(sources.map(r=>r.group??r.property));
  const groups=new Map();
  function add(origin,key,row){
    if(!groups.has(key))groups.set(key,{origin,rows:[]});groups.get(key).rows.push(row);
  }
  for(const p of model.props)if(p.modified||p.disabled!==undefined||model.colorName===p.name) {
    const disabled=p.disabled!==undefined&&!p.modified;
    add(p.modified||disabled?'Inspector overrides':'Color preview','override',{key:'override/'+p.name,name:p.name,prop:p,changed:p.modified,raw:disabled?p.disabled:p.value,
      state:disabled?'disabled':'active',toggle:p.modified||disabled,remove:p.modified||disabled,effective:!disabled,override:true});
  }
  for(const d of [...sources].reverse()) {
    if(d.state==='deleted')continue;
    const base=props.get(d.group??d.property);if(!base)continue;
    const isSide=d.side>=0, isSpacing=d.group!==undefined;
    const p=isSide?{...base,label:String(d.value),value:String(d.value)}:isSpacing?{...base,label:String(d.raw)}:base;
    const filename=typeof d.file==='string'&&d.file?d.file.split('/').pop():'stylesheet';
    const origin=d.kind==='rule'?d.origin+' · '+filename+':'+d.line:d.origin;
    const state=p.modified&&(d.state==='active'||d.state==='partial')?'overridden':d.state;
    add(origin,origin,{key:d.key,name:d.css??d.property,prop:p,side:d.side,changed:d.kind==='spacingOverride'&&(state==='active'||state==='partial'),state,raw:d.raw,resolved:d.value,file:d.file,line:d.line,
      effective:state==='active'||state==='partial',toggle:true,remove:true});
  }
  for(const p of model.props)if(p.visible&&!reported.has(p.name)&&!p.modified&&p.disabled===undefined)
    add('Native properties','native',{key:'native/'+p.name,name:p.name,prop:p,state:'active',effective:true});
  const names=model.props.filter(p=>!p.modified&&!p.visible&&!reported.has(p.name)&&p.name.toLowerCase().includes((form?.query??'').toLowerCase()));
  const choose=p=>{if(p)setForm({...form,selected:p.name,value:p.value,replace:true});};
  function keys(e) {
    if(!edit&&!form)return false;
    if(e.key==='Escape'){setEdit(null);setForm(null);return true;}
    if(e.ctrlKey&&e.key.toLowerCase()==='a'){
      if(edit)setEdit({...edit,replace:true});else setForm({...form,replace:true});return true;
    }
    if(edit){
      if(e.key==='Enter'){
        send(edit.side>=0?'setEdge':'set',(edit.side>=0?edit.key:edit.prop)+'\n'+edit.value);return true;
      }
      const v=typeKey(e,edit.value,edit.replace);if(v!==undefined){setEdit({...edit,value:v,replace:false});return true;}
    }else{
      if(e.key==='Enter'){
        if(form.selected)send('set',form.selected+'\n'+form.value);
        else choose(names[form.index]??names[0]);return true;
      }
      if(!form.selected&&(e.key==='ArrowDown'||e.key==='ArrowUp')){
        setForm({...form,index:Math.max(0,Math.min(names.length-1,form.index+(e.key==='ArrowDown'?1:-1)))});return true;
      }
      const k=form.selected?'value':'query', v=typeKey(e,form[k],form.replace);
      if(v!==undefined){setForm({...form,[k]:v,replace:false,index:0});return true;}
    }
    return false;
  }
  return <column onKeyDown={keys}>{space(6)}
    <row style={{height:26}}><Label style={{grow:1,...font,color:rule,height:26}}>{'element.style {'}</Label>
      {model.editable&&<Btn tag="add" style={{width:48,height:22,color:accent,backgroundColor:paper,borderWidth:1,borderColor:line,borderRadius:3,fontFamily:'Ubuntu'}} onClick={()=>{setEdit(null);setForm(form?null:{query:'',index:0,replace:true});}}>+ 添加</Btn>}
      {pad(4)}{model.editable&&<Btn tag="reset" style={{width:39,height:22,color:muted,backgroundColor:paper,borderWidth:1,borderColor:line,borderRadius:3,fontFamily:'Ubuntu'}} onClick={()=>{setEdit(null);setForm(null);send('reset');}}>重置</Btn>}
    </row>
    {form&&<column style={{backgroundColor:chrome}}>
      <Btn onClick={()=>setForm({...form,replace:true})} style={{textAlign:'left',color:accent,backgroundColor:select}}>
        {form.selected?form.selected+': '+form.value:(form.query||'Filter available properties…')}</Btn>
      {!form.selected&&names.slice(Math.max(0,form.index-2),Math.max(0,form.index-2)+4).map(p=>
        <Btn key={p.name} tag={'add-'+p.name} onClick={()=>choose(p)} style={{height:22,textAlign:'left',backgroundColor:names[form.index]===p?select:paper}}>{p.name}</Btn>)}
      {form.selected&&<Btn style={{textAlign:'right',color:accent}} onClick={()=>send('set',form.selected+'\n'+form.value)}>Apply</Btn>}
    </column>}
    {model.error&&<Label style={{color:'#BA1A1A'}}>{model.error}</Label>}
    {[...groups.entries()].map(([group,{origin,rows}])=><column key={group}>
      <Label style={{height:19,fontSize:10,color:dim}}>{origin}</Label>
      <column gap={4}>{rows.map(r=><Declaration key={r.key} row={r} width={model.declarationWidth} hovered={model.hoverRow==='declaration-'+r.key} editing={edit?.key===r.key?edit.value:undefined}
        onToggle={()=>send(r.override?'overrideToggle':'toggle',r.override?r.prop.name:r.key)}
        onDelete={()=>send(r.override?'overrideDelete':'delete',r.override?r.prop.name:r.key)}
        onPick={()=>send('color',r.prop.name)}
        onEdit={()=>{setForm(null);setEdit({key:r.key,prop:r.prop.name,side:r.side,value:r.prop.value,replace:true});}}/>)}</column>
    </column>)}
    {!model.editable&&<Label style={{color:dim}}>Select a single native child to edit styles.</Label>}
    <Label style={{height:20,color:muted}}>{'}'}</Label>
    {model.color&&<view uiTag="picker-anchor" style={{height:303}}/>}
    {space(6)}{divider}<BoxModel box={model.box}/>
  </column>;
}
export function Inspector({model,action}){
  const send=(kind,arg='')=>action(kind,model.token+'\n'+arg);
  const key=model.focusBox?.[2];
  const checked=key?.startsWith('override/')?model.props.some(p=>p.name===key.slice(9)&&p.modified):
    !key||!sourceList(model).some(r=>r.key===key&&r.state==='disabled');
  return <stack><column style={{backgroundColor:paper}}>
    <InspectorTabs tab={model.tab} onTab={name=>send('tab',name)}/>
    <row><view style={{width:12,height:1}}/><column style={{grow:1}}>
      {!model.selected?<Label style={{color:muted}}>No element selected</Label>:
        model.tab==='Computed'?<Computed model={model}/>:<Styles key={model.token} model={model} send={send}/>}
    </column><view style={{width:12,height:1}}/></row>
    <view uiTag="scroll-end" style={{height:3}}/>
  </column>{model.focusBox&&<DeclarationFocus box={model.focusBox} checked={checked}/>}</stack>;
}
