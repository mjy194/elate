// Tailwind Forms' checked path (16-unit SVG), flattened onto Elate's vector grid.
// The form control uses background-origin: border-box, so its SVG fills all 14×14 dp.
const tick='732 288 741 298 747 310 750 323 750 337 747 350 741 362 732 372 432 672 422 681 410 687 397 690 383 690 370 687 358 681 348 672 228 552 219 542 213 530 210 517 210 503 213 490 219 478 228 468 238 459 250 453 263 450 277 450 290 453 302 459 312 468 390 545 648 288 658 279 670 273 683 270 697 270 710 273 722 279 732 288';

export function DeclarationToggle({checked,disabled=false,backdropClass='insp-paper',tag,onChange}) {
  // The enabled hit/focus target is independent of the CSS declaration's checked state.
  // Paint after the button so the toolkit's generic button focus border doesn't leak through.
  const state=checked?(disabled?'insp-checked-disabled':'insp-checked'):'';
  return <stack className="insp-square">
    <button flat disabled={disabled} uiTag={tag} className="insp-square" onKeyDown={e=>e.key==='Enter'} onClick={disabled?undefined:onChange}>{''}</button>
    <view className={'insp-square '+backdropClass}/>
    <icon uiTag={'art-'+tag} outline={checked?tick:''} className={'insp-square insp-tick '+state}/>
  </stack>;
}

// Decorative only; the keyboard halo never enlarges pointer hit-testing. The
// rectangle comes from the focused native button's real unscrolled layout.
export function DeclarationFocus({box:[x,y],checked}) {
  if(x<4||y<4)
    return null;
  return <row><view className="insp-focus-offset" style={{width:x-4}}/><column className="insp-focus-column"><view style={{height:y-4}}/>
    <stack className="insp-focus-box">
      <view className={'insp-focus-box insp-focus-ring'+(checked?' insp-focus-checked':'')}/>
      <row><view className="insp-focus-gap"/><column className="insp-focus-inner"><view className="insp-focus-inset"/><view className="insp-focus-cutout"/></column></row>
    </stack>
  </column></row>;
}
