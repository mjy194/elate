import {loadStyleSheet, render} from 'elate/react';
import theme from './workbench.css';
import titlebar from './titlebar.css';
import elements from './elements.css';
import inspector from './inspector.css';
import {WorkbenchChrome} from './chrome.jsx';
import {Elements} from './elements.jsx';
import {Inspector} from './inspector.jsx';

for (const sheet of [theme, titlebar, elements, inspector]) loadStyleSheet(sheet);

// Each root has its own input focus and retained scene. The inspected application has no channel.
const channel=globalThis.__eltMessages;
const components={titlebar:WorkbenchChrome,elements:Elements,styles:Inspector};
const action=(name,value='')=>{
  if(typeof name==='string'&&/^[a-zA-Z][\w-]{0,40}$/.test(name))channel.post(name+'\n'+String(value));
};
let listener;
const listen=fn=>{listener=fn;return ()=>{if(listener===fn)listener=undefined;};};
channel.listen(message=>{
  if(message.startsWith('event:'))return typeof listener==='function' && listener(...JSON.parse(message.slice(6)))===true;
  if(!message.startsWith('model:'))return false;
  const [name,model]=JSON.parse(message.slice(6));
  const Component=components[name];
  if(!Component||!model||typeof model!=='object')return false;
  render(<Component model={model} action={action} listen={listen}/>);
  return true;
});
