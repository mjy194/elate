// Tailwind Forms' checked path (16-unit SVG), flattened onto Elate's vector grid.
// The form control uses background-origin: border-box, so its SVG fills all 14×14 dp.
const tick='732 288 741 298 747 310 750 323 750 337 747 350 741 362 732 372 432 672 422 681 410 687 397 690 383 690 370 687 358 681 348 672 228 552 219 542 213 530 210 517 210 503 213 490 219 478 228 468 238 459 250 453 263 450 277 450 290 453 302 459 312 468 390 545 648 288 658 279 670 273 683 270 697 270 710 273 722 279 732 288';
const side=14, square={width:side,height:side};
const space=h=><view style={{height:h}}/>;
const gap=w=><view style={{width:w,height:1}}/>;

export function DeclarationToggle({checked,disabled=false,backdrop='#FFFFFF',tag,onChange}) {
  // The enabled hit/focus target is independent of the CSS declaration's checked state.
  // Paint after the button so the toolkit's generic button focus border doesn't leak through.
  return <stack style={square}>
    <button flat disabled={disabled} uiTag={tag} style={square} onKeyDown={e=>e.key==='Enter'} onClick={disabled?undefined:onChange}>{''}</button>
    <view style={{...square,backgroundColor:backdrop}}/>
    <icon uiTag={'art-'+tag} outline={checked?tick:''} style={{...square,borderRadius:2,
      backgroundColor:checked?(disabled?'#809BD8':'#0037B0'):'#FFFFFF',color:'#FFFFFF',
      borderWidth:checked?0:1,borderColor:'#E1E2EB'}}/>
  </stack>;
}

// Decorative only; the keyboard halo never enlarges pointer hit-testing. The
// rectangle comes from the focused native button's real unscrolled layout.
export function DeclarationFocus({box:[x,y],checked}) {
  if(x<4||y<4)return null;
  return <row>{gap(x-4)}<column style={{width:22}}>{space(y-4)}
    <stack style={{width:22,height:22}}>
      <view style={{width:22,height:22,borderRadius:6,borderWidth:2,borderColor:checked?'#2563EB':'#92B1F5'}}/>
      <row>{gap(2)}<column style={{width:18}}>{space(2)}<view style={{width:18,height:18,borderRadius:4,borderWidth:2,borderColor:'#FFFFFF'}}/></column></row>
    </stack>
  </column></row>;
}
