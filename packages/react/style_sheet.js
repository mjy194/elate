// Production CSS subset for the native renderer. No browser DOM is involved.
const properties = {
  width: ['width', 'dp'], height: ['height', 'dp'], 'flex-grow': ['grow', 'integer'],
  padding: ['padding', 'spacing'], margin: ['margin', 'spacing'], gap: ['gap', 'dp'], 'grid-template-columns': ['columns', 'tracks'],
  'background-color': ['backgroundColor', 'color'], color: ['color', 'color'],
  'border-color': ['borderColor', 'color'], 'border-width': ['borderWidth', 'dp'],
  'box-sizing': ['boxSizing', 'box'],
  'border-radius': ['borderRadius', 'dp'], 'font-size': ['fontSize', 'dp'],
  'font-family': ['fontFamily', 'family'], 'font-weight': ['fontWeight', 'weight'], 'text-align': ['textAlign', 'align'],
  '-elate-hover-border-color': ['hoverBorderColor', 'color'],
};
const edgeNames=['Top','Right','Bottom','Left'];
for (const group of ['padding','margin'])
  for (const side of edgeNames) properties[group+'-'+side.toLowerCase()] = [group+side,'dp'];

function spacingSides(value) {
  if (typeof value!=='string' && typeof value!=='number') throw new TypeError('Expected 1–4 nonnegative integer edge lengths');
  const tokens=String(value).trim().split(/\s+/);
  if(tokens.length>4) throw new TypeError('Expected at most four edge lengths');
  const nums=tokens.map(token=>{
    const m=/^(\d+)(?:px|dp)?$/.exec(token);
    if(!m || Number(m[1])>32767) throw new TypeError('Invalid edge length: '+token);
    return Number(m[1]);
  });
  const [t,r=t,b=t,l=r]=nums;
  return [t,r,b,l];
}
function compact(v){return v.every(x=>x===v[0]) ? v[0] : v.join(' ');}
export function normalizeSpacing(value){return compact(spacingSides(value));}
export function edgeProperty(name){
  const match=/^(padding|margin)(Top|Right|Bottom|Left)?$/.exec(name);
  return match && [match[1],edgeNames.indexOf(match[2])];
}

// Expand each authored declaration at its position in the cascade. Shorthands
// remain a single inspectable/toggleable source even when one side is shadowed.
export function resolveDeclarations(rows, masked, winners) {
  const values={}, spaces={};
  for(const row of rows) {
    if(masked?.has(row.key)) continue;
    const {property,value}=row, edge=edgeProperty(property);
    if(!edge){values[property]=value; winners?.set(property,row.key); continue;}
    const [group,index]=edge, sides=spacingSides(value);
    const target=spaces[group]??=[0,0,0,0];
    for(let i=0;i<4;i++) if(index===-1 || index===i){
      target[i]=index===-1?sides[i]:sides[0];
      winners?.set(group+i,row.key);
    }
    if(index>=0 && String(value).trim().split(/\s+/).length!==1) throw new TypeError('Longhand needs one length');
  }
  for(const [name,v] of Object.entries(spaces)) values[name]=compact(v);
  return values;
}
const variable = /^--[a-zA-Z_][\w-]*$/;
const classSelector = /^\.[a-zA-Z_][\w-]*$/;
const themeSelector = /^\[data-theme\s*=\s*["']([\w-]+)["']\]$/;
const varRef = /^var\(\s*(--[\w-]+)(?:\s*,\s*([^()]*))?\s*\)$/;

function valueOf(name, value) {
  const [alias, type] = properties[name];
  if (type === 'spacing') {
    return [alias,normalizeSpacing(value)];
  } else if (type === 'color') {
    if (value === 'transparent' || /^#(?:[0-9a-f]{3,4}|[0-9a-f]{6}|[0-9a-f]{8})$/i.test(value)) return [alias, value];
  } else if (type === 'box') {
    if (value === 'border-box' || value === '-elate-overlay') return [alias, value];
  } else if (type === 'weight') {
    if (value === 'bold') return [alias, 700];
    if (value === 'normal') return [alias, 400];
    if (/^[4567]00$/.test(value)) return [alias, Number(value)];
  } else if (type === 'family') {
    const match = /^(["'])(.*)\1$/.exec(value);
    const family = match ? match[2] : value;
    if (['system-ui', 'Space Mono', 'Space Grotesk', 'Ubuntu'].includes(family)) return [alias, family];
  } else if (type === 'align') {
    if (['left', 'center', 'right'].includes(value)) return [alias, value];
  } else if (type === 'tracks') {
    const match = /^repeat\(\s*(\d+)\s*,\s*1fr\s*\)$/.exec(value);
    if (match && Number(match[1]) >= 1 && Number(match[1]) <= 256) return [alias, Number(match[1])];
  } else {
    const match = (type === 'dp' ? /^(\d+)(?:px|dp)?$/ : /^(\d+)$/).exec(value);
    if (match) {
      const n = Number(match[1]);
      if (n <= (['grow','borderWidth','borderRadius','fontSize'].includes(alias) ? 256 : 32767))
        return [alias, n];
    }
  }
  throw new TypeError(`Invalid Elate CSS declaration: ${name}: ${value}`);
}

function declarations(text, isVariables) {
  const result = [];
  for (const item of text.split(';')) {
    if (!item.trim()) continue;
    const separator = item.indexOf(':');
    if (separator < 0) throw new SyntaxError(`Invalid Elate CSS declaration: ${item.trim()}`);
    const name = item.slice(0, separator).trim(), value = item.slice(separator + 1).trim();
    if (isVariables ? !variable.test(name) : !Object.hasOwn(properties, name))
      throw new SyntaxError(`Unsupported Elate CSS property: ${name}`);
    if (!value) throw new SyntaxError(`Empty Elate CSS property: ${name}`);
    result.push([name, value]);
  }
  return result;
}

function resolveVariable(value, variables, visiting = new Set()) {
  const match = varRef.exec(value);
  if (!match) {
    if (value.startsWith('var(')) throw new SyntaxError(`Unsupported Elate CSS variable: ${value}`);
    return value;
  }
  const name = match[1];
  if (visiting.has(name)) throw new SyntaxError(`Cyclic Elate CSS variable: ${name}`);
  const raw = variables.get(name) ?? match[2];
  if (!raw?.trim()) throw new SyntaxError(`Undefined Elate CSS variable: ${name}`);
  visiting.add(name);
  return resolveVariable(raw.trim(), variables, visiting);
}

// Allow theme variables as a whole shorthand or as individual lengths. Do not
// flatten parentheses indiscriminately: "var(--p)3" is not two CSS lengths.
function spacingVariables(value, variables) {
  if (!value.includes('var(')) return value;
  const result=[], visiting=new Set();
  function append(text){
    let rest=text.trim();
    while (rest) {
      const match=/^(var\([^()]*\)|[^()\s]+)(?=\s|$)/.exec(rest);
      if (!match) throw new SyntaxError('Invalid spacing variable: '+rest);
      const token=match[1], ref=varRef.exec(token);
      if (ref) {
        const name=ref[1], raw=variables.get(name)??ref[2];
        if (!raw?.trim() || visiting.has(name) || visiting.size>=64) throw new SyntaxError('Undefined, cyclic or excessively nested spacing variable: '+name);
        visiting.add(name);
        append(raw);
        visiting.delete(name);
      } else {
        if(result.length>=4) throw new TypeError('Expected at most four edge lengths');
        result.push(token);
      }
      rest=rest.slice(token.length).trimStart();
    }
  }
  append(value);
  return result.join(' ');
}

export function parseStyleSheet(source, filename = '') {
  if (typeof source !== 'string') throw new TypeError('Elate CSS expects a style sheet string');
  // Keep offsets intact so a rule location still names the original source line.
  const clean = source.replace(/\/\*[\s\S]*?\*\//g, comment => comment.replace(/[^\n]/g, ' '));
  const root = new Map(), themes = new Map(), rules = [];
  const blocks = /([^{}]+)\{([^{}]*)\}/g;
  let consumed = 0, previousOffset = 0, sourceLine = 1;
  for (const match of clean.matchAll(blocks)) {
    if (clean.slice(consumed, match.index).trim()) throw new SyntaxError('Malformed Elate CSS');
    consumed = match.index + match[0].length;
    const selectors = match[1].split(',').map(x => x.trim());
    if (selectors.every(x => x === ':root' || themeSelector.test(x))) {
      const decl = declarations(match[2], true);
      for (const item of selectors) {
        const name = themeSelector.exec(item)?.[1];
        const destination = name ? (themes.get(name) ?? new Map()) : root;
        for (const [key, value] of decl) destination.set(key, value);
        if (name) themes.set(name, destination);
      }
    } else if (selectors.every(x => classSelector.test(x))) {
      const start = match.index + match[1].search(/\S/);
      for (; previousOffset < start; ++previousOffset) if (clean.charCodeAt(previousOffset) === 10) ++sourceLine;
      const line = sourceLine;
      rules.push([selectors.map(x => x.slice(1)), declarations(match[2], false), line]);
    } else throw new SyntaxError(`Unsupported Elate CSS selector: ${match[1].trim()}`);
  }
  if (clean.slice(consumed).trim()) throw new SyntaxError('Malformed Elate CSS');
  const compiled = new Map();
  for (const name of new Set(['', ...themes.keys()])) {
    const values = new Map([...root, ...(themes.get(name) ?? [])]);
    compiled.set(name, rules.map(([classes, raw, line], rule) => [
      classes, raw.map(([key, rawValue], declaration) => {
        const [property, value] = valueOf(key, properties[key][1]==='spacing'?spacingVariables(rawValue,values):resolveVariable(rawValue, values));
        return {key: 'css/' + rule + '/' + declaration, property, value, raw: rawValue, css: key,
          kind: 'rule', origin: classes.map(x => '.' + x).join(', '), file: filename, line};
      })]));
  }
  function matched(className, theme) {
    if (className == null || className === '') return [];
    if (typeof className !== 'string') throw new TypeError('className must be a string');
    const words = new Set(className.trim().split(/\s+/));
    return (compiled.get(theme) ?? compiled.get('')).filter(([classes]) => classes.some(x => words.has(x)));
  }
  return {
    declarations(className, theme) { return matched(className, theme).flatMap(([, group]) => group); },
    resolve(className, theme) {
      return resolveDeclarations(matched(className,theme).flatMap(([, group]) => group));
    },
  };
}
