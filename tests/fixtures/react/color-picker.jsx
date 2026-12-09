import { createRef } from 'react';
import { render } from 'elate/react';
import { ColorPicker } from 'elate/react/color-picker';
globalThis.actions=[];
globalThis.presentation=[];
globalThis.formats=[];
let generation=0;
globalThis.pickerRef=createRef();
globalThis.mountPicker=(sample,initialColor='#abc',initialFormat='HEX')=>{
  if(typeof globalThis.__eltMessages !== 'undefined') throw Error('ordinary consumer has OS message capability');
  const request=sample==='delayed'?()=>new Promise(resolve=>{globalThis.sampleResult=resolve;}):
      sample?async()=> '#13579b':undefined;
  render(<ColorPicker key={++generation} ref={pickerRef} initialColor={initialColor} initialFormat={initialFormat}
    onPresentation={s=>presentation.push(s)} onFormatChange={m=>formats.push(m)}
    onPreview={c=>actions.push('preview:'+c)} onCommit={c=>actions.push('commit:'+c)}
    onCancel={()=>actions.push('cancel')} requestSample={request}/>);
};

