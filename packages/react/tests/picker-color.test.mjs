import assert from 'node:assert/strict';
import { describe, it } from 'node:test';
import { canonical, format, parseColor, presets, rgbOf } from '../components/picker-color.js';

function assertRgbClose(actual, expected, eps = 1e-6) {
  assert.equal(actual.length, 3);
  for (let i = 0; i < 3; ++i) {
    assert.ok(
      Math.abs(actual[i] - expected[i]) <= eps,
      `channel ${i}: expected ${expected[i]}, got ${actual[i]}`,
    );
  }
}

describe('picker-color rgbOf()', () => {
  it('computes all six hue sectors and achromatic values', () => {
    assertRgbClose(rgbOf({ h: 0 / 6, s: 1, v: 1 }), [1, 0, 0]);
    assertRgbClose(rgbOf({ h: 1 / 6, s: 1, v: 1 }), [1, 1, 0]);
    assertRgbClose(rgbOf({ h: 2 / 6, s: 1, v: 1 }), [0, 1, 0]);
    assertRgbClose(rgbOf({ h: 3 / 6, s: 1, v: 1 }), [0, 1, 1]);
    assertRgbClose(rgbOf({ h: 4 / 6, s: 1, v: 1 }), [0, 0, 1]);
    assertRgbClose(rgbOf({ h: 5 / 6, s: 1, v: 1 }), [1, 0, 1]);
    assertRgbClose(rgbOf({ h: 0.3, s: 0, v: 0.5 }), [0.5, 0.5, 0.5]);
    assertRgbClose(rgbOf({ h: 0.3, s: 1, v: 0 }), [0, 0, 0]);
  });

  it('wraps negative and >= 1 hue values', () => {
    assertRgbClose(rgbOf({ h: -1 / 6, s: 1, v: 1 }), [1, 0, 1]);
    assertRgbClose(rgbOf({ h: -1.5, s: 1, v: 1 }), [0, 1, 1]);
    assertRgbClose(rgbOf({ h: 1 + 2 / 6, s: 1, v: 1 }), [0, 1, 0]);
  });
});

describe('picker-color canonical() and format()', () => {
  it('omits alpha consistently when alpha rounds to 255 (e.g. a = 0.999)', () => {
    const redAlmostOpaque = { h: 0, s: 1, v: 1, a: 0.999 };
    assert.equal(canonical(redAlmostOpaque), '#FF0000');
    assert.equal(format(redAlmostOpaque, 'HEX'), '#FF0000');
    assert.equal(format(redAlmostOpaque, 'RGB'), 'rgb(255 0 0)');
    assert.equal(format(redAlmostOpaque, 'HSL'), 'hsl(0deg 100% 50%)');
    assert.ok(!format(redAlmostOpaque, 'RGB').includes('/ 1'));
    assert.ok(!format(redAlmostOpaque, 'HSL').includes('/ 1'));
  });

  it('includes alpha consistently when alpha rounds below 255', () => {
    const nearOpaque = { h: 0, s: 1, v: 1, a: 0.998 };
    assert.equal(canonical(nearOpaque), '#FF0000FE');
    assert.equal(format(nearOpaque, 'RGB'), 'rgb(255 0 0 / 0.996)');
    assert.equal(format(nearOpaque, 'HSL'), 'hsl(0deg 100% 50% / 0.996)');

    const half = { h: 0, s: 1, v: 1, a: 0.5 };
    assert.equal(canonical(half), '#FF000080');
    assert.equal(format(half, 'RGB'), 'rgb(255 0 0 / 0.502)');
    assert.equal(format(half, 'HSL'), 'hsl(0deg 100% 50% / 0.502)');

    const transparent = { h: 0, s: 1, v: 1, a: 0 };
    assert.equal(canonical(transparent), '#FF000000');
    assert.equal(format(transparent, 'RGB'), 'rgb(255 0 0 / 0)');
    assert.equal(format(transparent, 'HSL'), 'hsl(0deg 100% 50% / 0)');
  });

  it('clamps out-of-range alpha and formats achromatic HSL', () => {
    assert.equal(canonical({ h: 0, s: 0, v: 1, a: 1.5 }), '#FFFFFF');
    assert.equal(format({ h: 0, s: 0, v: 1, a: 1.5 }, 'HSL'), 'hsl(0deg 0% 100%)');
    assert.equal(canonical({ h: 0, s: 0, v: 0, a: -0.25 }), '#00000000');
    assert.equal(format({ h: 0, s: 0, v: 0, a: -0.25 }, 'RGB'), 'rgb(0 0 0 / 0)');
    assert.equal(format({ h: 0, s: 0, v: 0, a: 1 }, 'HSL'), 'hsl(0deg 0% 0%)');
    assert.equal(format({ h: -1 / 6, s: 1, v: 1, a: 1 }, 'HSL'), 'hsl(300deg 100% 50%)');
  });
});

describe('picker-color parseColor()', () => {
  it('parses transparent and preserves oldHue', () => {
    const parsed = parseColor('  TRANSPARENT ', 0.42);
    assert.deepEqual(parsed, { h: 0.42, s: 0, v: 0, a: 0 });
  });

  it('parses 3-, 4-, 6-, and 8-digit hex colors', () => {
    assert.equal(canonical(parseColor('#f0a')), '#FF00AA');
    assert.equal(canonical(parseColor('#f0a8')), '#FF00AA88');
    assert.equal(canonical(parseColor('#2468ac')), '#2468AC');
    assert.equal(canonical(parseColor('#2468ac80')), '#2468AC80');
    assert.equal(canonical(parseColor('0f8', 0, 'HEX')), '#00FF88');
    assert.equal(canonical(parseColor('0f8c', 0, 'HEX')), '#00FF88CC');
    assert.equal(parseColor('#12'), null);
    assert.equal(parseColor('#12345'), null);
    assert.equal(parseColor('#1234567'), null);
    assert.equal(parseColor('ff0000', 0, 'RGB'), null);
  });

  it('preserves oldHue for achromatic hex and rgb inputs', () => {
    const grayHex = parseColor('#808080', 0.75);
    assert.equal(grayHex.h, 0.75);
    assert.equal(grayHex.s, 0);

    const grayRgb = parseColor('rgb(128 128 128)', 0.33);
    assert.equal(grayRgb.h, 0.33);
    assert.equal(grayRgb.s, 0);
  });

  it('parses functional and bare RGB/RGBA syntax including percentages', () => {
    assert.equal(canonical(parseColor('rgb(16 32 48)')), '#102030');
    assert.equal(canonical(parseColor('rgba(255, 0, 128, 0.5)')), '#FF008080');
    assert.equal(canonical(parseColor('rgb(100% 60% 20% / 50%)')), '#FF993380');
    assert.equal(canonical(parseColor('rgb(100% 50% 0% / 50%)')), '#FF7F0080');
    assert.equal(canonical(parseColor('255 128 0 / 25%', 0, 'RGB')), '#FF800040');
    assert.equal(canonical(parseColor('100%, 0%, 100%, 100%', 0, 'RGB')), '#FF00FF');
  });

  it('parses functional and bare HSL/HSLA syntax including negative hues', () => {
    assert.equal(canonical(parseColor('hsl(120deg 100% 50%)')), '#00FF00');
    assert.equal(canonical(parseColor('hsla(-60, 100%, 50%, 0.5)')), '#FF00FF80');
    assert.equal(canonical(parseColor('hsl(-120deg 100% 50% / 1)')), '#0000FF');
    assert.equal(canonical(parseColor('hsl(720deg 100% 50%)')), '#FF0000');
    assert.equal(canonical(parseColor('240 100% 50%', 0, 'HSL')), '#0000FF');
    assert.equal(canonical(parseColor('hsl(0 0% 0%)')), '#000000');
  });

  it('rejects malformed or out-of-range inputs', () => {
    assert.equal(parseColor(null), null);
    assert.equal(parseColor(123), null);
    assert.equal(parseColor('#' + 'f'.repeat(80)), null);
    assert.equal(parseColor('rgb(256 0 0)'), null);
    assert.equal(parseColor('rgb(-1 0 0)'), null);
    assert.equal(parseColor('rgb(101% 0% 0%)'), null);
    assert.equal(parseColor('rgb(10 20 30 / 1.5)'), null);
    assert.equal(parseColor('rgb(10 20 30 / 0.5 / 0.2)'), null);
    assert.equal(parseColor('rgb(10 20)'), null);
    assert.equal(parseColor('hsl(120 100 50%)'), null);
    assert.equal(parseColor('hsl(120 100% 50)'), null);
    assert.equal(parseColor('unknown(1 2 3)'), null);
  });

  it('exports valid preset colors', () => {
    assert.equal(presets.length, 24);
    for (const hex of presets) {
      assert.equal(canonical(parseColor(hex)), hex);
    }
  });
});
