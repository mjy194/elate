import {render,loadStyleSheet} from 'elate/react';
import css from './cascade.css';
loadStyleSheet(css, 'cascade.css');
let inline=9;
function App(){return <column className="first second" padding={11} style={{padding:inline,backgroundColor:'#111'}}>
  <row uiTag="edges-row"><button className="edged" style={{width:40,height:20}}>B</button><button style={{width:10,height:20}}>C</button></row>
</column>;}
const draw=()=>render(<App/>);
globalThis.edgeTheme=()=>loadStyleSheet(':root { --pad: 6px; --edge-top: 9px; --edge-margin: 8px; }', 'cascade-theme.css');
globalThis.testTheme=()=>loadStyleSheet(':root { --pad: 5px; --edge-top: 2px; --edge-margin: 1px; }', 'cascade-theme.css');
globalThis.testJSX=()=>{inline=14;draw();};
draw();
