// Device-independent picker values use straight sRGB and an independent opacity.
// Rounding for an RGB/HSL label never changes the stored colour.
const unit = n => Math.max(0, Math.min(1, n));
const digits = n => Math.round(unit(n) * 255).toString(16).padStart(2, '0').toUpperCase();
const wrap = n => (n % 1 + 1) % 1;

export function rgbOf({h,s,v}) {
  const x = wrap(h) * 6, i = Math.floor(x), f = x-i;
  const p=v*(1-s), q=v*(1-s*f), t=v*(1-s*(1-f));
  return [[v,t,p],[q,v,p],[p,v,t],[p,q,v],[t,p,v],[v,p,q]][i];
}
export function canonical(color) {
  const alpha = digits(color.a);
  return '#' + rgbOf(color).map(digits).join('') + (alpha === 'FF' ? '' : alpha);
}
function fromRgb(r,g,b,a,oldHue) {
  const v=Math.max(r,g,b), d=v-Math.min(r,g,b);
  const h=d===0?oldHue:wrap((v===r?(g-b)/d:v===g?(b-r)/d+2:(r-g)/d+4)/6);
  return {h,s:v ? d/v : 0,v,a};
}
export function format(color, mode) {
  const {h,s,v,a}=color;
  const alphaByte = Math.round(unit(a) * 255);
  const alpha = alphaByte < 255 ? ' / ' + Number((alphaByte / 255).toFixed(3)) : '';
  if(mode==='RGB') return 'rgb('+rgbOf(color).map(n=>Math.round(n*255)).join(' ')+alpha+')';
  if(mode==='HSL') {
    const l=v*(1-s/2), sl=l===0||l===1 ? 0 : (v-l)/Math.min(l,1-l);
    return 'hsl('+Math.round(wrap(h)*360)+'deg '+Math.round(sl*100)+'% '+Math.round(l*100)+'%'+alpha+')';
  }
  return canonical(color);
}
const scalar=/^[+-]?(?:\d+(?:\.\d*)?|\.\d+)$/;
function number(input,min,max) {
  if(!scalar.test(input)) return null;
  const n=Number(input);return Number.isFinite(n)&&n>=min&&n<=max?n:null;
}
function ratio(input,max,percentRequired=false) {
  if(input.endsWith('%')) {
    const n=number(input.slice(0,-1),0,100);return n===null?null:n/100;
  }
  if(percentRequired) return null;
  const n=number(input,0,max);return n===null?null:n/max;
}
export function parseColor(source, oldHue=0, mode='HEX') {
  if(typeof source!=='string'||source.length>80) return null;
  const str=source.trim().toLowerCase();
  if(str==='transparent') return {h:oldHue,s:0,v:0,a:0};
  if(str.startsWith('#') || mode==='HEX' && /^[a-f0-9]+$/.test(str)) {
    let raw=str.replace(/^#/,'');
    if(!/^(?:[0-9a-f]{3}|[0-9a-f]{4}|[0-9a-f]{6}|[0-9a-f]{8})$/.test(raw)) return null;
    if(raw.length<=4) raw=Array.from(raw,c=>c+c).join('');
    const [r,g,b,a]=[0,2,4,6].map(i=>i===raw.length?1:parseInt(raw.slice(i,i+2),16)/255);
    return fromRgb(r,g,b,a,oldHue);
  }
  const fn=/^(rgb|rgba|hsl|hsla)\(([^()]*)\)$/.exec(str);
  const kind=fn ? fn[1].slice(0,3).toUpperCase() : mode;
  if(kind!=='RGB'&&kind!=='HSL') return null;
  const body=(fn?fn[2]:str).trim();
  let channels, alpha='1';
  if(body.includes(',')) {
    const parts=body.split(',').map(s=>s.trim());
    if(parts.length===4) alpha=parts.pop();
    channels=parts;
  } else {
    const parts=body.split('/').map(s=>s.trim());
    if(parts.length>2) return null;
    channels=parts[0].split(/\s+/); if(parts.length===2) alpha=parts[1];
  }
  if (channels.length!==3) return null;
  const a=ratio(alpha,1);
  if(a===null) return null;
  if(kind==='RGB'){
    const rgb=channels.map(c=>ratio(c,255));return rgb.includes(null)?null:fromRgb(...rgb,a,oldHue);
  }
  const hue=number(channels[0].replace(/deg$/,''),-1e7,1e7);
  const s=ratio(channels[1],1,true),l=ratio(channels[2],1,true);
  if(hue===null||s===null||l===null)return null;
  const v=l+s*Math.min(l,1-l);
  return {h:wrap(hue/360), s:v===0?0:unit(2*(1-l/v)),v,a};
}
export const presets = [
  '#C93B2B','#EC4899','#7C5CFC','#0037B0','#1D4ED8','#0284C7','#006591','#0F766E',
  '#16A34A','#B45309','#FFFFFF','#F5F6FF','#E7E8F8','#DFE2F5','#C4C5D7','#8E90A6',
  '#6B7280','#4B5563','#374151','#1F2937','#151B2E','#111827','#090D16','#000000',
];
