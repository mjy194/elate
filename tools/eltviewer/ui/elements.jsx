import {tree, search as lens} from './elements-symbols.js';

const wedge = {down:'330 410 640 410 490 720',right:'336 405 646 558 336 715'};

// These are committed React rows, not reconstructed pseudo-elements. Size reservations use
// measurements of the actual code font provided by the host, including CJK and monitor DPI.
function runs(m,row,room) {
  const out=[];
  let available=room;
  const w = s => Object.hasOwn(m.widths,s) ? m.widths[s] : 0;
  const add=(s,kind='tree-punctuation',limit=available) => {
    const width = Math.max(0,Math.min(available,limit,w(s)));
    if (width && s)
      out.push(<text key={out.length} className={'tree-code tree-token '+kind} style={{width}}>{s}</text>);
    available-=width;
  };
  if (row.end) {
    add('</'+row.name+'>');
    return out;
  }
  if (row.name === '#text') {
    add(row.text,'tree-text-node');
    return out;
  }
  add('<');
  add(row.name,row.sel?'tree-selected-name':row.native?(row.enabled?'tree-native':'tree-disabled'):'tree-component');
  const tail = row.branch||row.text?'>' : ' />';
  const close = row.text && !row.branch ? '</'+row.name+'>' : '';
  const reserve=w(tail)+w(close)+Math.min(w(row.text),Math.max(0,available-w(tail)-w(close)));
  let truncated=false;
  for (const [name,raw] of row.props) {
    const quoted=raw.startsWith('"');
    const value=quoted?raw:raw==='[function]'||raw==='[object]'?'{…}':'{'+raw+'}';
    if (w(' '+name)+w('=')+w(value)>available-reserve) {
      if (w(' …')<=available-reserve)
        add(' …');
      truncated=true;
      break;
    }
    add(' '+name,'tree-property');
    add('=');
    add(value,quoted?'tree-string':'tree-expression');
  }
  if (row.branch&&!row.open&&!truncated&&w(' …')<=available-reserve)
    add(' …');
  add(tail);
  if (close) {
    if (w(row.text)<=available-w(close))
      add(row.text,'tree-content');
    else if (available>=w(close)+w('…')) {
      add(row.text,'tree-content',available-w(close)-w('…'));
      add('…');
    }
    add(close);
  }
  return out;
}

function TreeRow({m,row,act}) {
  const width=Math.max(0,m.width-20), offset=row.indent;
  const mark=row.sel ? (m.widths['== $0']??36)+5 : 0;
  const tokenRoom=Math.max(0,width-22-offset-mark-4);
  const rails=Array.from({length:Math.floor(offset/13)},(_,i)=><row key={i} className="tree-rail">
    <view className="tree-rail-before"/><view className="tree-guide"/><view className="tree-rail-after"/>
  </row>);
  return <row className="tree-row"><view className="tree-inset"/>
    <stack className={row.sel?'tree-item tree-selected':row.hot?'tree-item tree-hot':'tree-item'}>
      <button uiTag={'elements-row-'+row.id} flat className="tree-row" onClick={()=>act('select',row.id)}>{''}</button>
      <row className="tree-row">{rails}<view className="tree-branch-before"/>
        {row.branch&&!row.end
          ? <iconButton uiTag={'elements-branch-'+row.id} outline={row.open?wedge.down:wedge.right}
                className={row.sel?'tree-branch tree-selected-branch':'tree-branch'}
                onClick={()=>act('branch',row.id)}/>
          : <view className="tree-leaf"/>}
        <view className="tree-branch-after"/>
        <row className="tree-tokens">{runs(m,row,tokenRoom)}<view className="tree-fill"/></row>
        {row.sel&&<text className="tree-code tree-marker" style={{width:mark}}>== $0</text>}<view className="tree-row-end"/>
      </row>
    </stack><view className="tree-inset"/>
  </row>;
}

function Toolbar({m,act}) {
  const searchWidth=Math.max(0,Math.min(160,m.width-123));
  return <column className="tree-toolbar">
    <row className="tree-tools"><view className="tree-tools-start"/>
      <column className="tree-picker-box"><view className="tree-picker-top"/>
        <stack className={m.pick?'tree-picker tree-selected':'tree-picker'}>
          <button uiTag="elements-pick" flat onClick={()=>act('pick')}>{''}</button>
          <row className="tree-row"><view className="tree-icon-gap"/><icon outline={tree} className="tree-picker-icon"/><view className="tree-icon-gap"/></row>
        </stack>
      </column>
      <text className="tree-title">{m.react?'Elements':'Native tree'}</text>
      <column className="tree-search-box" style={{width:searchWidth}}><view className="tree-search-top"/>
        <stack className={m.searchFocus?'tree-search tree-focused':'tree-search'}>
          <button uiTag="elements-search" flat className="tree-search-row" onClick={()=>act('search')}>{''}</button>
          <row className="tree-search-row"><view className="tree-icon-gap"/><icon outline={lens} className="tree-search-icon"/><view className="tree-search-gap"/>
            <text className={m.search?'tree-query':'tree-query tree-placeholder'}>{m.search||'筛选 (Ctrl+F)'}</text><view className="tree-search-gap"/>
          </row>
        </stack>
      </column><view className="tree-tools-end"/>
    </row><view className="tree-divider"/>
  </column>;
}

function SourceLink({m,act}) {
  return <column className="tree-footer">
    <view className="tree-divider"/>
    <button uiTag="elements-source" flat disabled={!m.file} className={m.file?'tree-code tree-link':'tree-code tree-link tree-disabled'}
      onClick={()=>act('source',m.selected)}>{m.file?'  ↗ '+m.file:'  无 JSX 源码位置'}</button>
  </column>;
}
function SourceView({m,act}) {
  // Embedded text only. Render code as text controls, never evaluate it. The coordinates
  // shown are 1-based JSX construction-site coordinates, not the component definition.
  return <column uiTag="elements-source-view" className="tree-panel">
    <row className="tree-toolbar">
      <button flat uiTag="elements-source-back" className="tree-back" onClick={()=>act('back')}>‹ 返回</button>
      <text className="tree-code tree-filename">{m.file}</text><view className="tree-icon-gap"/>
    </row>
    <view className="tree-divider"/>
    {m.lines.map(([n,value])=>{
      const current=n===m.line;
      return <row key={n} className={current?'tree-line tree-selected':'tree-line'}>
        <text className={current?'tree-code tree-number tree-current-number':'tree-code tree-number'}>{String(n)}</text><view className="tree-line-gap"/>
        <text uiTag={current?'elements-source-line':undefined}
              className={current?'tree-code tree-source tree-current-source':'tree-code tree-source'}>{value}</text>
      </row>;
    })}
  </column>;
}

export function Elements({model:m,action}) {
  if (!m || m.width<=0 || m.height<=0)
    return null;
  const act=(name,id='')=>action(name,m.epoch+':'+id);
  if (m.source)
    return <SourceView m={m} act={act}/>;
  const h=Math.max(0,m.height-39-(m.selected?24:0));
  return <column uiTag="elements-tree" className="tree-panel" style={{height:m.height}}>
    <Toolbar m={m} act={act}/><view className="tree-list-top"/>
    <stack style={{height:h}}>
      <column>{m.rows.length?m.rows.map(row=><TreeRow key={row.id+':'+row.end} m={m} row={row} act={act}/>)
        :<text className="tree-code tree-empty">{m.search?'    No matches':'    No inspectable tree'}</text>}</column>
      {m.thumb>0&&<row style={{height:h}}><view className="tree-fill"/>
        <column className="tree-track" style={{height:m.track}}><view style={{height:Math.max(0,m.thumbTop)}}/>
          <view className="tree-thumb" style={{height:m.thumb}}/>
        </column><view className="tree-track-end"/>
      </row>}
    </stack>
    {m.selected&&<SourceLink m={m} act={act}/>}
  </column>;
}
