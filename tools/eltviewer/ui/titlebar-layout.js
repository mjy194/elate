// Same logical coordinates feed the JSX controls and the native drag marker. Only text
// measurement comes from the host (using the active monitor and available fallback fonts).
export const titleHeight = 44;
export const dpiLabels = ['1x (96)', '1.25x (120)', '1.5x (144)', '2x (192)', '3x (288)'];
export const widths = ['390px', '540px', '720px', '自适应'];
export const dpiShort = dpiLabels.map(label => label.split(' ')[0]);

export function arrangeTitlebar(m) {
  const width = m.windowWidth, narrow = width < 400, compact = width < 1024;
  const box = (x, w, h) => ({x, y: Math.floor((titleHeight - h) / 2), w, h});
  const g = {compact, windows: [], presets: [], visibleName: m.name};
  const size = narrow ? 22 : 28, gap = narrow ? 2 : 4;
  let right = width - (narrow ? 4 : 12);
  for (let i = 2; i >= 0; --i) {
    g.windows[i] = box(right - size, size, 28);
    right -= size + gap;
  }
  right -= 9 - gap;
  g.divider = box(right, 1, 16);
  right -= 8;
  if (!compact) {
    const end = right;
    right -= 3;
    for (let i = widths.length - 1; i >= 0; --i) {
      const border = i === m.widthIndex ? 2 : 0, w = 16 + m.presets[i] + border;
      g.presets[i] = box(right - w, w, (i === 3 ? 18 : 20) + border);
      right -= w + (i ? 4 : 0);
    }
    right -= 3;
    g.group = box(right, end - right, 28);
    right -= 8;
    const w = 40 + m.dpi + m.longDpi;
    g.dpi = box(right - w, w, 22);
  } else {
    const w = Math.max(...m.presets) + 18;
    g.group = box(right - w, w, 24);
    right -= w + 4;
    const dw = narrow ? 44 : 70;
    g.dpi = box(right - dw, dw, 24);
  }
  // At exceptionally small sizes prefer the real window actions; never stack live inputs.
  if (g.dpi.x < 0) g.dpi = null;
  const end = (g.dpi?.x ?? (g.group.x >= 0 ? g.group.x : Math.max(0, g.divider.x))) - 12;
  let x = 12;
  const textEnd = end - 64 - 25;
  if (x + 20 <= textEnd) {
    g.logo = box(x, 20, 20);
    x += 28;
    if (x + m.brand <= textEnd) {
      g.brand = box(x, m.brand, 20);
      x += m.brand + 8;
      const nameWidth = m.nameWidths[m.nameWidths.length - 1] || 0;
      if (nameWidth && x + m.dash + 20 <= textEnd) {
        g.dash = box(x, m.dash, 16);
        x += m.dash + 8;
        g.name = box(x, Math.min(nameWidth, textEnd - x), 16);
        if (g.name.w < nameWidth) {
          let n = m.nameWidths.findIndex(w => w + m.suffix > g.name.w);
          if (n < 0) n = m.nameWidths.length;
          g.visibleName = m.suffix <= g.name.w ? [...m.name].slice(0, n).join('') + '…' : '';
        }
        x += g.name.w + 8;
      }
    }
    g.fileDivider = box(x + 4, 1, 14);
    x += 17;
  }
  if (x + 64 <= end) { g.open = box(x, 28, 28); x += 36; }
  if (x + 28 <= end) { g.reload = box(x, 28, 28); x += 28; }
  g.drag = {x, y: 0, w: Math.max(0, end + 12 - x), h: titleHeight};
  if (g.dpi) {
    const w = Math.min(width, Math.max(g.dpi.w, m.longDpi + 18));
    g.menu = {x: Math.max(0, Math.min(g.dpi.x, width - w)), y: g.dpi.y + g.dpi.h + 2, w, h: 24*dpiLabels.length};
  }
  return g;
}

