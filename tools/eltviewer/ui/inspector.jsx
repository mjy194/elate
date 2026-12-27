import {DeclarationToggle,DeclarationFocus} from './declaration-toggle.jsx';
import {useEffect,useRef,useState} from 'react';

function Label({children,className=''}){
  return <text className={'insp-label '+className}>{String(children??'')}</text>;
}
function Btn({children,onClick,className='',width,tag}){
  return <button flat uiTag={tag} className={'insp-button '+className} style={width===undefined?undefined:{width}} onClick={onClick}>{String(children??'')}</button>;
}
const divider=<view className="insp-divider"/>;

export function InspectorTabs({tab,onTab}){
  return <column className="insp-tabs">
    <row className="insp-tab-bar">{['Styles','Computed'].map(name=>
      <column key={name} className={name==='Styles'?'insp-tab-bar insp-styles-tab':'insp-tab-bar insp-computed-tab'}>
        <Btn tag={'tab-'+name} onClick={()=>onTab(name)} className={tab===name?'insp-heading insp-tab insp-active':'insp-heading insp-tab'}>{name}</Btn>
        <view className={tab===name?'insp-indicator insp-selected':'insp-indicator'}/>
      </column>)}<view className="insp-fill"/></row>{divider}
  </column>;
}

const side=(outer,inner)=>[inner[1]-outer[1],outer[2]-inner[2],outer[3]-inner[3],inner[0]-outer[0]];
const sides=v=>v.every(x=>x===v[0])?String(v[0]):v.join(' / ');
const extent=rect=>(rect[2]-rect[0])+' × '+(rect[3]-rect[1]);
function Band({label,number,children}){
  return <column className={'insp-band insp-'+label}>
    <row className="insp-band-header"><Label className="insp-band-text">{label}</Label>
      <Label className="insp-band-text insp-right">{number}</Label></row>{children}
  </column>;
}
export function BoxModel({box}){
  return <column uiTag="box-model">
    <Label className="insp-heading insp-box-title">Box Model</Label>
    {!box?<Label className="insp-dim">No single native layout box.</Label>:
    <Band label="margin" number={box.marginBox?sides(side(box.marginBox,box.outer)):'n/a'}>
      <Band label="border" number={sides(side(box.outer,box.paddingBox))}>
        <Band label="padding" number={sides(side(box.paddingBox,box.content))}>
          <Label className="insp-content">{extent(box.content)}</Label>
        </Band>
      </Band>
    </Band>}
  </column>;
}

export function Computed({model}){
  return <column><view className="insp-computed-start"/>{model.computed.map(([name,value])=><column key={name}>
    <row className="insp-computed-row"><Label className="insp-cell insp-muted">{name}</Label>
      <Label className={'insp-cell insp-right '+(name==='Layout Pass'?'insp-pass':name==='C++ Render Node'?'insp-active':'')}>{value}</Label></row>
    <view className="insp-computed-divider"/></column>)}<view className="insp-computed-end"/><BoxModel box={model.box}/></column>;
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
function ControlSlot({children}) {
  return <column className="insp-control-slot"><view className="insp-control-inset"/>{children}</column>;
}
function DeclarationField({width,tag,className,label,strike,onClick}) {
  if (width<=0)
    return null;
  return <column className="insp-row" style={{width}}>
    <view className="insp-text-inset"/>
    <stack className="insp-field" style={{width}}>
      <Btn tag={tag} className={'insp-field '+className} width={width} onClick={onClick}>{label}</Btn>
      {strike&&<column className="insp-field" style={{width}}><view className="insp-strike-inset"/><view className={strike}/></column>}
    </stack>
  </column>;
}

export function Declaration({row,width,hovered,editing,onEdit,onPick,onToggle,onDelete}){
  const [details,show]=useState(false);
  const p=row.prop, hidden=row.state==='disabled', loses=row.state==='overridden';
  const value=String(editing??(row.changed||row.effective?p.label:row.raw));
  const color=p.kind==='color' ? row.effective?p.value:typeof row.resolved==='string'?row.resolved:null : null;
  const {nameWidth,valueWidth}=declarationLayout(width,row.name,value,Boolean(color));
  const backdrop=hovered?(hidden?'insp-disabled-hover':'insp-hover'):'insp-paper';
  const nameState=hidden?'insp-disabled-name':loses?'insp-dim':'insp-name';
  const valueState=hidden?'insp-disabled-value':row.changed?'insp-modified':loses?'insp-muted':'';
  const valueBackdrop=editing!==undefined?'insp-choice':row.changed?'insp-changed':backdrop;
  return <column>
    <row className="insp-row"><view className="insp-indent"/><row uiTag={'declaration-'+row.key} className={'insp-declaration '+backdrop}>
      <view className="insp-pad"/>
      {row.toggle?<ControlSlot>
        <DeclarationToggle backdropClass={backdrop} checked={!hidden} tag={'toggle-'+row.key} onChange={onToggle}/>
      </ControlSlot>:<view className="insp-placeholder"/>}
      <view className="insp-gap"/>
      <DeclarationField width={nameWidth} tag={'name-'+row.key} label={row.name} strike={hidden&&'insp-name-strike'}
        onClick={()=>show(!details)} className={'insp-left '+backdrop+' '+nameState}/>
      <view className="insp-gap"/><column className="insp-colon-slot"><view className="insp-text-inset"/>
        <Label className={hidden?'insp-colon insp-disabled-colon':'insp-colon insp-muted'}>:</Label>
      </column>
      <view className="insp-pad"/><view className="insp-fill"/>
      {color&&<><ControlSlot><button flat uiTag={'swatch-'+row.key} className="insp-swatch"
        style={{backgroundColor:color}} onClick={onPick}>{''}</button></ControlSlot><view className="insp-gap"/></>}
      <DeclarationField width={valueWidth} tag={'value-'+row.key} label={value} strike={hidden&&editing===undefined&&'insp-value-strike'}
        onClick={onEdit} className={'insp-right '+valueState+' '+valueBackdrop}/>
      <view className="insp-gap"/>
      {row.remove?<ControlSlot><Btn tag={'delete-'+row.key} className={'insp-square insp-dim '+backdrop} onClick={onDelete}>×</Btn></ControlSlot>:<view className="insp-placeholder"/>}
      <view className="insp-pad"/>
    </row></row>
    {details&&<column className="insp-panel">
      <Label className="insp-row insp-active">{row.state+' · '+(row.file?row.file+':'+row.line:row.key)}</Label>
      <Label className="insp-row insp-rule">{String(row.raw??row.prop.value)+' → '+(row.effective?row.prop.value:String(row.resolved??row.raw))}</Label>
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
  return <column onKeyDown={keys}><view className="insp-section-gap"/>
    <row className="insp-toolbar"><Label className="insp-heading insp-toolbar insp-grow insp-rule">{'element.style {'}</Label>
      {model.editable&&<Btn tag="add" className="insp-action insp-add insp-active" onClick={()=>{setEdit(null);setForm(form?null:{query:'',index:0,replace:true});}}>+ 添加</Btn>}
      <view className="insp-pad"/>{model.editable&&<Btn tag="reset" className="insp-action insp-reset insp-muted" onClick={()=>{setEdit(null);setForm(null);send('reset');}}>重置</Btn>}
    </row>
    {form&&<column className="insp-panel">
      <Btn onClick={()=>setForm({...form,replace:true})} className="insp-left insp-active insp-choice">
        {form.selected?form.selected+': '+form.value:(form.query||'Filter available properties…')}</Btn>
      {!form.selected&&names.slice(Math.max(0,form.index-2),Math.max(0,form.index-2)+4).map(p=>
        <Btn key={p.name} tag={'add-'+p.name} onClick={()=>choose(p)} className={names[form.index]===p?'insp-option insp-choice':'insp-option'}>{p.name}</Btn>)}
      {form.selected&&<Btn className="insp-right insp-active" onClick={()=>send('set',form.selected+'\n'+form.value)}>Apply</Btn>}
    </column>}
    {model.error&&<Label className="insp-error">{model.error}</Label>}
    {[...groups.entries()].map(([group,{origin,rows}])=><column key={group}>
      <Label className="insp-origin insp-dim">{origin}</Label>
      <column className="insp-group">{rows.map(r=><Declaration key={r.key} row={r} width={model.declarationWidth} hovered={model.hoverRow==='declaration-'+r.key} editing={edit?.key===r.key?edit.value:undefined}
        onToggle={()=>send(r.override?'overrideToggle':'toggle',r.override?r.prop.name:r.key)}
        onDelete={()=>send(r.override?'overrideDelete':'delete',r.override?r.prop.name:r.key)}
        onPick={()=>send('color',r.prop.name)}
        onEdit={()=>{setForm(null);setEdit({key:r.key,prop:r.prop.name,side:r.side,value:r.prop.value,replace:true});}}/>)}</column>
    </column>)}
    {!model.editable&&<Label className="insp-dim">Select a single native child to edit styles.</Label>}
    <Label className="insp-row insp-muted">{'}'}</Label>
    {model.color&&<view uiTag="picker-anchor" className="insp-picker-anchor"/>}
    <view className="insp-section-gap"/>{divider}<BoxModel box={model.box}/>
  </column>;
}
export function Inspector({model,action}){
  const send=(kind,arg='')=>action(kind,model.token+'\n'+arg);
  const key=model.focusBox?.[2];
  const checked=key?.startsWith('override/')?model.props.some(p=>p.name===key.slice(9)&&p.modified):
    !key||!sourceList(model).some(r=>r.key===key&&r.state==='disabled');
  return <stack><column className="insp-paper">
    <InspectorTabs tab={model.tab} onTab={name=>send('tab',name)}/>
    <row><view className="insp-gutter"/><column className="insp-grow">
      {!model.selected?<Label className="insp-muted">No element selected</Label>:
        model.tab==='Computed'?<Computed model={model}/>:<Styles key={model.token} model={model} send={send}/>}
    </column><view className="insp-gutter"/></row>
    <view uiTag="scroll-end" className="insp-scroll-end"/>
  </column>{model.focusBox&&<DeclarationFocus box={model.focusBox} checked={checked}/>}</stack>;
}
