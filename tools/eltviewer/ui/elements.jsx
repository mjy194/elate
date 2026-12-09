import {tree, search as lens} from './elements-symbols.js';

const c = {paper:'#ffffff',chrome:'#f3f2fe',border:'#c4c5d7',ink:'#1a1b23',muted:'#434655',cyan:'#006591',
  accent:'#0037b0',selection:'#c9e6ff',hover:'#ededf9',onSelection:'#004666',string:'#5c1900',green:'#15803d'};
const font = {fontFamily:'Space Mono',fontSize:11,textAlign:'left'};
const plain = {fontFamily:'Ubuntu',fontSize:11,textAlign:'left'};
const wedge = {down:'330 410 640 410 490 720',right:'336 405 646 558 336 715'};
const gap = (n,h=1) => <view style={{width:Math.max(0,n),height:h}}/>;
const space = h => <view style={{height:Math.max(0,h)}}/>;
const text = (s,st) => <text style={{...font,height:24,color:c.ink,...st}}>{s}</text>;

// These are committed React rows, not reconstructed pseudo-elements. Size reservations use
// measurements of the actual code font provided by the host, including CJK and monitor DPI.
function runs(m,row,room) {
  const out=[];
  let available=room;
  const w = s => Object.hasOwn(m.widths,s) ? m.widths[s] : 0;
  const add=(s,color,limit=available) => {
    const width = Math.max(0,Math.min(available,limit,w(s)));
    if (width && s) out.push(<text key={out.length} style={{...font,width,height:24,color}}>{s}</text>);
    available-=width;
  };
  if (row.end) { add('</'+row.name+'>',c.muted);return out; }
  if (row.name === '#text') { add(row.text,c.green);return out; }
  add('<',c.muted);
  add(row.name,row.sel?c.onSelection:row.native?(row.enabled?c.cyan:c.muted):c.ink);
  const tail = row.branch||row.text?'>' : ' />';
  const close = row.text && !row.branch ? '</'+row.name+'>' : '';
  const reserve=w(tail)+w(close)+Math.min(w(row.text),Math.max(0,available-w(tail)-w(close)));
  let truncated=false;
  for (const [name,raw] of row.props) {
    const quoted=raw.startsWith('"');
    const value=quoted?raw:raw==='[function]'||raw==='[object]'?'{…}':'{'+raw+'}';
    if (w(' '+name)+w('=')+w(value)>available-reserve) {
      if (w(' …')<=available-reserve) add(' …',c.muted);
      truncated=true;break;
    }
    add(' '+name,c.cyan);add('=',c.muted);add(value,quoted?c.string:c.accent);
  }
  if (row.branch&&!row.open&&!truncated&&w(' …')<=available-reserve) add(' …',c.muted);
  add(tail,c.muted);
  if (close) {
    if (w(row.text)<=available-w(close)) add(row.text,c.ink);
    else if (available>=w(close)+w('…')) {
      add(row.text,c.ink,available-w(close)-w('…'));add('…',c.muted);
    }
    add(close,c.muted);
  }
  return out;
}

function TreeRow({m,row,act}) {
  const h=24, width=Math.max(0,m.width-20), offset=row.indent;
  const bg=row.sel?c.selection:row.hot?c.hover:c.paper;
  const mark=row.sel ? (m.widths['== $0']??36)+5 : 0;
  const tokenRoom=Math.max(0,width-22-offset-mark-4);
  const rails=Array.from({length:Math.floor(offset/13)},(_,i)=><row key={i} style={{width:13,height:h}}>
    {gap(9)}<view style={{width:1,height:h,backgroundColor:c.border}}/>{gap(3)}
  </row>);
  return <row style={{height:h}}>{gap(10)}
    <stack style={{grow:1,height:h,backgroundColor:bg}}>
      <button uiTag={'elements-row-'+row.id} flat style={{height:h}} onClick={()=>act('select',row.id)}>{''}</button>
      <row style={{height:h}}>{rails}{gap(7)}
        {row.branch&&!row.end
          ? <iconButton uiTag={'elements-branch-'+row.id} outline={row.open?wedge.down:wedge.right}
                style={{width:14,height:h,color:row.sel?c.onSelection:c.muted}}
                onClick={()=>act('branch',row.id)}/>
          : gap(14)}
        {gap(1)}
        <row style={{grow:1,height:h}}>{runs(m,row,tokenRoom)}<view style={{grow:1,height:1}}/></row>
        {row.sel&&text('== $0',{width:mark,color:c.accent,textAlign:'right'})}{gap(4)}
      </row>
    </stack>{gap(10)}
  </row>;
}

function Toolbar({m,act}) {
  const searchWidth=Math.max(0,Math.min(160,m.width-123));
  return <column style={{height:31,backgroundColor:c.chrome}}>
    <row style={{height:30}}>{gap(6)}
      <column style={{width:27,height:30}}>{space(3)}
        <stack style={{height:24,backgroundColor:m.pick?c.selection:c.chrome}}>
          <button uiTag="elements-pick" flat onClick={()=>act('pick')}>{''}</button>
          <row style={{height:24}}>{gap(5)}<icon outline={tree} style={{width:17,height:24,color:c.accent}}/>{gap(5)}</row>
        </stack>
      </column>
      {text(m.react?'Elements':'Native tree',{...plain,fontSize:12,fontWeight:700,grow:1,height:30})}
      <column style={{width:searchWidth,height:30}}>{space(4)}
        <stack style={{height:22,backgroundColor:c.paper,borderWidth:1,borderColor:m.searchFocus?c.accent:c.border}}>
          <button uiTag="elements-search" flat style={{height:22}} onClick={()=>act('search')}>{''}</button>
          <row style={{height:22}}>{gap(5)}<icon outline={lens} style={{width:14,height:22,color:c.muted}}/>{gap(4)}
            {text(m.search||'筛选 (Ctrl+F)',{...plain,height:22,grow:1,color:m.search?c.ink:c.muted})}{gap(4)}
          </row>
        </stack>
      </column>{gap(12)}
    </row><view style={{height:1,backgroundColor:c.border}}/>
  </column>;
}

function SourceLink({m,act}) {
  return <column style={{height:24,backgroundColor:c.chrome}}>
    <view style={{height:1,backgroundColor:c.border}}/>
    <button uiTag="elements-source" flat disabled={!m.file} style={{...font,height:23,color:m.file?c.accent:c.muted}}
      onClick={()=>act('source',m.selected)}>{m.file?'  ↗ '+m.file:'  无 JSX 源码位置'}</button>
  </column>;
}
function SourceView({m,act}) {
  // Embedded text only. Render code as text controls, never evaluate it. The coordinates
  // shown are 1-based JSX construction-site coordinates, not the component definition.
  return <column uiTag="elements-source-view" style={{backgroundColor:c.paper}}>
    <row style={{height:31,backgroundColor:c.chrome}}>
      <button flat uiTag="elements-source-back" style={{...plain,width:56,height:31,color:c.accent,textAlign:'center'}}
        onClick={()=>act('back')}>‹ 返回</button>
      {text(m.file,{height:31,grow:1,fontWeight:700})}{gap(5)}
    </row>
    <view style={{height:1,backgroundColor:c.border}}/>
    {m.lines.map(([n,value])=><row key={n} style={{height:20,backgroundColor:n===m.line?c.selection:c.paper}}>
      {text(String(n),{height:20,width:42,textAlign:'right',color:n===m.line?c.accent:c.muted})}{gap(7)}
      <text uiTag={n===m.line?'elements-source-line':undefined}
            style={{...font,grow:1,height:20,color:n===m.line?c.onSelection:c.ink}}>{value}</text>
    </row>)}
  </column>;
}

export function Elements({model:m,action}) {
  if (!m || m.width<=0 || m.height<=0) return null;
  const act=(name,id='')=>action(name,m.epoch+':'+id);
  if (m.source) return <SourceView m={m} act={act}/>;
  const h=Math.max(0,m.height-39-(m.selected?24:0));
  return <column uiTag="elements-tree" style={{height:m.height,backgroundColor:c.paper}}>
    <Toolbar m={m} act={act}/>{space(8)}
    <stack style={{height:h}}>
      <column>{m.rows.length?m.rows.map(row=><TreeRow key={row.id+':'+row.end} m={m} row={row} act={act}/>)
        :text(m.search?'    No matches':'    No inspectable tree',{color:c.muted,height:38})}</column>
      {m.thumb>0&&<row style={{height:h}}><view style={{grow:1,height:1}}/>
        <column style={{width:4,height:m.track,backgroundColor:c.chrome}}>{space(m.thumbTop)}
          <view style={{height:m.thumb,backgroundColor:c.muted}}/>
        </column>{gap(2)}
      </row>}
    </stack>
    {m.selected&&<SourceLink m={m} act={act}/>}
  </column>;
}
