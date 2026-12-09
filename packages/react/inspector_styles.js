// Style source records and temporary masks are scoped to a mounted host node. No source is rewritten.
// The same authored var() is re-resolved on theme changes; changed JSX values invalidate their old masks.
import {edgeProperty,normalizeSpacing,resolveDeclarations} from './style_sheet.js';

const masks = new WeakMap(), overrides=new WeakMap();
export function authoredStyles(kind, props, sheet, theme) {
  const rows = [...sheet.declarations(props.className, theme)];
  const inline = (property, value, attr) => {
    if (value === undefined || value === null) return;
    rows.push({key:(attr?'prop/':'inline/')+property, kind:attr?'attribute':'inline',
      origin:attr?'JSX property':'JSX style',property,raw:String(value),value});
  };
  for(const [name,value] of Object.entries(props.style ?? {})) inline(name,value,false);
  const container = kind === 'column' || kind === 'row' || kind === 'grid';
  if(container) {
    inline('padding',props.padding,true); inline('gap',props.gap,true);
    if(kind === 'grid') inline('columns',props.columns,true);
  }
  return rows;
}
export function inspectorStyles(handle, rows, publish, refresh) {
  const state = masks.get(handle) ?? new Map();
  const signature = row => JSON.stringify([row.property,row.origin,row.file,row.raw]);
  const live = new Map(rows.map(row => [row.key,row]));
  const authored = [...rows];
  const groupSignature = name => JSON.stringify(authored.filter(row => edgeProperty(row.property)?.[0]===name)
    .map(row => [row.key,signature(row)]));
  const edited=overrides.get(handle)??new Map();
  for(const [key,entry] of edited){
    const base=entry.from===undefined?undefined:live.get(entry.from);
    const current=entry.from===undefined?groupSignature(entry.property):base&&signature(base);
    if(current!==entry.signature){edited.delete(key);continue;}
    const row={...base,key,property:entry.property,kind:'spacingOverride',origin:'Inspector overrides',
      raw:String(entry.value),value:entry.value};
    live.set(key,row);rows.push(row);
  }
  for (const [key,mask] of state) {
    const row=live.get(key);
    if(!row || signature(row)!==mask.signature) state.delete(key);
  }
  const winner=new Map(), values=resolveDeclarations(rows,state,winner);
  const trace=rows.map(row=>{
    const edge=edgeProperty(row.property);
    const keys=!edge?[row.property]:edge[1]===-1?[0,1,2,3].map(i=>edge[0]+i):[edge[0]+edge[1]];
    const active=keys.filter(k=>winner.get(k)===row.key).length;
    return {...row,...(edge?{group:edge[0],side:edge[1]}:{}),
      state:state.get(row.key)?.mode??(active===keys.length?'active':active?'partial':'overridden')};
  });
  // Report only data. Native passes even malicious metadata as an escaped string to the tools UI.
  publish(handle, JSON.stringify(trace), command => {
    function override(key,entry){
      // Both forms are Inspector declarations. An edit takes the latest position,
      // but toggling it off must still reveal the previous declaration.
      edited.delete(key);edited.set(key,entry);state.delete(key);
    }
    if(command==='reset'){
      if(!state.size&&!edited.size)return false;state.clear();edited.clear();
    } else if(command.startsWith('spacing:')){
      const split=command.indexOf('\n',8);
      if(split<0)return false;
      const property=command.slice(8,split);
      if(property!=='padding' && property!=='margin')return false;
      let value;
      try{value=normalizeSpacing(command.slice(split+1));}catch{return false;}
      override('spacing/'+property,{property,signature:groupSignature(property),value});
    } else if(command.startsWith('edge:')){
      const split=command.indexOf('\n',5);
      if(split<0)return false;
      const key=command.slice(5,split), row=live.get(key), raw=command.slice(split+1).trim();
      if(!row || !(edgeProperty(row.property)?.[1]>=0) || !/^\d+(?:px|dp)?$/.test(raw))return false;
      const value=Number.parseInt(raw,10);if(value>32767)return false;
      const from=edited.get(key)?.from??key;
      override('edge/'+row.property,{property:row.property,from,signature:signature(live.get(from)),value});
    } else {
      const separator=command.indexOf(':');
      if(separator<0)return false;
      const op=command.slice(0,separator), key=command.slice(separator+1), row=live.get(key);
      if(!row || (op!=='toggle' && op!=='delete'))return false;
      if(op==='delete'&&edited.has(key)) {edited.delete(key);state.delete(key);}
      else if(op==='toggle' && state.has(key)) state.delete(key);
      else state.set(key,{mode:op==='delete'?'deleted':'disabled',signature:signature(row)});
    }
    masks.set(handle,state);overrides.set(handle,edited);refresh();return true;
  });
  return values;
}
