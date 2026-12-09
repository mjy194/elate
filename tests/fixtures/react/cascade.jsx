import {render,setStyleSheet,setTheme} from 'elate/react';
import css from './cascade.css';
setStyleSheet(css);
let inline=9;
function App(){return <column className="first second" padding={11} style={{padding:inline,backgroundColor:'#111'}}>
  <row uiTag="edges-row"><button className="edged" style={{width:40,height:20}}>B</button><button style={{width:10,height:20}}>C</button></row>
</column>;}
const draw=()=>render(<App/>);
globalThis.edgeTheme=()=>setTheme('edge');
globalThis.testTheme=()=>setTheme('dark');
globalThis.testJSX=()=>{inline=14;draw();};
draw();
