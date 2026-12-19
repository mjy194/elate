import assert from 'node:assert/strict';
import {arrangeTitlebar, dpiLabels, widths} from '../ui/titlebar-layout.js';

const m = {windowWidth:1280, name:'SmartHomeScreen.tsx', nameWidths: Array.from({length:19}, (_,i)=>(i+1)*7),
  brand:82,dash:7,dpi:21,longDpi:77,suffix:7,presets:[35,35,35,34],dpiIndex:0,widthIndex:0,uiScale:1};
const wide = arrangeTitlebar(m);
assert.equal(wide.logo.x,12);
assert.equal(wide.brand.x,40);
assert.equal(wide.windows[2].x+wide.windows[2].w,1268);
assert.equal(wide.drag.x,wide.reload.x+wide.reload.w);
assert.equal(wide.drag.x+wide.drag.w,wide.dpi.x);
assert.equal(wide.compact,false);
assert.equal(wide.presets.length,widths.length);
for(let dpiIndex=0; dpiIndex<dpiLabels.length; ++dpiIndex) {
  assert.deepEqual(arrangeTitlebar({...m,dpiIndex}),wide);
}
for(const width of [200,320,390,640,900,1023,1024,1280,1920]) {
  for (let widthIndex=0; widthIndex<4; ++widthIndex) {
    const g=arrangeTitlebar({...m,windowWidth:width,widthIndex});
    const candidates=[g.open,g.reload,g.drag,g.dpi,...(g.compact?[g.group]:g.presets),...g.windows]
      .filter(b=>b && b.x>=0 && b.w>0);
    for(const b of candidates) assert(b.x+b.w<=width);
    for(let i=0;i<candidates.length;++i)
      for(let j=i+1;j<candidates.length;++j)
        assert(candidates[i].x+candidates[i].w<=candidates[j].x|| candidates[j].x+candidates[j].w<=candidates[i].x,
          'no control or native drag region can cover another input');
    assert.equal(g.compact,width<1024);
  }
}
const name='🔰宽'.repeat(120)+'.tsx';
const long=arrangeTitlebar({...m,windowWidth:640,name,nameWidths:[...name].map((_,i)=>16*(i+1))});
assert(long.visibleName.endsWith('…') && !long.visibleName.includes('�'));
assert(long.name.w<=640 && long.reload.x+long.reload.w<=long.dpi.x);
console.log('PASS: independent DPI/width, all 4×9 widths, Unicode elision, logical drag/hit separation');
