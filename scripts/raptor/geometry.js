import assert from "node:assert/strict";
export function unit(a) {
  const length = Math.hypot(...a);
  return a.map((e) => e / length);
}
export const sub = (x, y) => x.map((v, i) => v - y[i]),
  mix = (a, b, t) => a.map((v, i) => v + (b[i] - v) * t);
const cross = (a, b) => a[0] * b[1] - a[1] * b[0],
  area = (a, b, c) => cross(sub(b, a), sub(c, a));
// Normalized outlines, with reversed winding around the holes in O, R and D.
// Keep the tailgate's shorter lettering and tighter spacing independent.
function contours(letterIndex, rear, lo) {
  const polys = [
    [[
      [0, 17],
      [10, 0],
      [100, 0],
      [100, 25],
      [19, 25],
      [19, 42],
      [100, 42],
      [100, 67],
      [19, 67],
      [
        19,
        100,
      ],
      [0, 100],
    ]],
    [[[0, 24], [18, 0], [82, 0], [100, 24], [100, 76], [82, 100], [18, 100], [
      0,
      76,
    ]], [
      [18, 28],
      [18, 72],
      [82, 72],
      [82, 28],
    ]],
    [[
      [0, 0],
      [82, 0],
      [100, 24],
      [100, 50],
      [89, 62],
      [100, 74],
      [100, 100],
      [81, 100],
      [81, 73],
      [19, 73],
      [19, 100],
      [0, 100],
    ], [[19, 27], [19, 47], [81, 47], [81, 27]]],
    [[[0, 0], [89, 0], [100, 17], [100, 100], [0, 100]], [
      [19, 28],
      [19, 72],
      [81, 72],
      [81, 38],
      [
        75,
        28,
      ],
    ]],
  ][letterIndex];
  if (rear) {
    if (letterIndex === 0) {
      polys[0][0] = [0, 27];
      polys[0][1] = [13, 0];
    }
    if (letterIndex === 1) {
      polys[0] = [[0, 25], [13, 0], [87, 0], [100, 25], [100, 75], [87, 100], [
        13,
        100,
      ], [0, 75]];
    }
    if (letterIndex === 2) {
      polys[0][1] = [87, 0];
      polys[0][4] = [92, 62];
    }
  }
  if (letterIndex === 0 && lo && rear) polys[0].splice(0, 2, [0, 0]);
  const gap = rear ? 9 : 15,
    span = rear ? 1084 : 1060,
    w = (span - 3 * gap) / 4,
    height = rear ? 82 : 96;
  return polys.map((c) =>
    c.map((
      [x, y],
    ) => [letterIndex * (w + gap) - span / 2 + w * x / 100, height * y / 100])
  );
}

// Miter directions for the stepped profiles around each outer and inner rim.
function inset(loop) {
  return loop.map((v, i) => {
    const a = unit(sub(v, loop.at(i - 1))),
      b = unit(sub(loop[(i + 1) % loop.length], v)),
      m = 1 + a[0] * b[0] + a[1] * b[1];
    return [-(a[1] + b[1]) / m, (a[0] + b[0]) / m];
  });
}

function triangulate(poly, tris) {
  const p = poly.slice();
  while (p.length > 2) {
    let best = -1, score = -1;
    for (let i = 0; i < p.length; i++) {
      const a = p.at(i - 1),
        b = p[i],
        c = p[(i + 1) % p.length],
        ar = area(a, b, c);
      if (ar < 1e-7) continue;
      const s = ar /
        (Math.hypot(...sub(a, b)) ** 2 + Math.hypot(...sub(a, c)) ** 2 +
          Math.hypot(...sub(b, c)) ** 2);
      if (s <= score) continue;
      if (
        p.some((q) =>
          q !== a && q !== b && q !== c && area(a, b, q) >= -1e-6 &&
          area(b, c, q) >= -1e-6 &&
          area(c, a, q) >= -1e-6
        )
      ) continue;
      score = s;
      best = i;
    }
    assert(best >= 0, "triangulation failed");
    tris.push([p.at(best - 1), p[(best + 1) % p.length], p[best]]);
    p.splice(best, 1);
  }
}

const proj = ([x, y]) => 0.38 * x + 0.925 * y;
// Cut the face into strips. Shared intersections keep the bevels connected
// to the face. Alternating normals on the high LOD simulate diagonal ribs.
function section(loops, step, striped) {
  const strips = [], segments = [], tris = [];
  const low = Math.min(...loops.flat().map(proj)),
    high = Math.max(...loops.flat().map(proj));
  const cuts = [];
  for (let d = low + step * 0.53; d < high - 0.5; d += step) {
    let fixed = d;
    for (const off of [0, 0.3, -0.3, 0.55, -0.55, 0.78, -0.78, 1, -1]) {
      if (loops.flat().every((p) => Math.abs(proj(p) - (d + off)) > 0.24)) {
        fixed = d + off;
        break;
      }
    }
    cuts.push(fixed);
  }
  if (
    loops.length > 1 &&
    !cuts.some((d) =>
      d > Math.min(...loops[1].map(proj)) && d < Math.max(...loops[1].map(proj))
    )
  ) cuts.push((high + low) / 2);
  cuts.sort((x, y) => x - y);
  const bin = (d) => cuts.filter((v) => v < d).length;
  for (let i = 0; i <= cuts.length; i++) strips.push(new Map());
  const spans = cuts.map(() => []);
  for (const loop of loops) {
    const edges = [];
    for (let i = 0; i < loop.length; i++) {
      const a = loop[i],
        b = loop[(i + 1) % loop.length],
        u = proj(a),
        v = proj(b),
        chain = [a];
      for (let j = 0; j < cuts.length; j++) {
        const r = (cuts[j] - u) / (v - u);
        if (r > 0 && r < 1) {
          const node = mix(a, b, r);
          spans[j].push(node);
          chain.push(node);
          if (striped) node.slope = (j % 2 ? 1 : -1) * 0.082;
        }
      }
      chain.push(b);
      chain.sort((p, q) => (proj(p) - proj(q)) * Math.sign(v - u));
      for (let j = 1; j < chain.length; j++) {
        strips[bin((proj(chain[j - 1]) + proj(chain[j])) * 0.5)].set(
          chain[j - 1],
          chain[j],
        );
      }
      edges.push(chain);
    }
    segments.push(edges);
  }
  for (const [j, span] of spans.entries()) {
    span.sort((a, b) => b[0] - a[0]);
    assert(span.length % 2 === 0);
    for (let k = 0; k < span.length; k += 2) {
      const [a, b] = span.slice(k, k + 2);
      strips[j].set(a, b);
      strips[j + 1].set(b, a);
    }
  }
  for (const links of strips) {
    while (links.size) {
      const root = links.keys().next().value, poly = [];
      let node = root;
      do {
        poly.push(node);
        const n = links.get(node);
        assert(n, "open edge");
        links.delete(node);
        node = n;
      } while (node !== root);
      triangulate(poly, tris);
    }
  }
  return { segments, tris };
}

// Each loop is clockwise on the outside, anticlockwise around a counter.
export function generate(letterIndex, rear, quality, step, side = false) {
  const small = quality < 2, lo = quality === 0;
  const loops = contours(letterIndex, rear, lo), dirs = loops.map(inset);
  // Each section is [inset, depth] in millimetres, from base to face.
  let profile = lo
    ? [[1, 0]]
    : side
    ? [[0, -46], [0, -8]]
    : small
    ? [[0, -14], [0, 0]]
    : rear
    ? (quality === 2
      ? [[0, -14], [0, -2], [2, 0], [4, 0], [5, -1.1]]
      : [[0, -14], [0, -2.6], [1.7, -0.35], [2.6, 0], [4.4, 0], [5.6, -1.35]])
    : (quality === 2
      ? [[0, -8], [0, -3.5], [2, 0], [4, 0], [5.6, -1.35]]
      : [[0, -8], [0, -3.6], [2.2, -0.45], [3.1, 0], [4.3, 0], [5.75, -1.45]]);
  if (letterIndex === 0 && quality === 3 && !side) {
    profile = rear
      ? [[0, -14], [0, -2.2], [2, 0], [4.5, -1]]
      : [[0, -8], [0, -3.5], [2, 0], [4, 0], [5.6, -1.35]];
  }
  const rings = profile.map(([s, z]) =>
    loops.map((l, k) =>
      l.map(([x, y], i) => [x + s * dirs[k][i][0], y + s * dirs[k][i][1], z])
    )
  );
  const { segments, tris } = side
    ? { tris: [] }
    : section(rings.at(-1), step, quality === 3 && step < 12);
  const faces = tris.map((tri) => ({ tri, part: 0 }));
  for (let r = rings.length - 2; r >= 0; r--) {
    const prev = rings[r], next = rings[r + 1];
    for (let k = 0; k < loops.length; k++) {
      for (let i = 0; i < prev[k].length; i++) {
        const j = (i + 1) % prev[k].length,
          A = prev[k][i],
          B = prev[k][j],
          C = next[k][j],
          D = next[k][i];
        const chain = (!side && r === rings.length - 2)
          ? segments[k][i]
          : [D, C];
        const part = r + 1;
        const g = Math.floor((chain.length - 1) / 2);
        for (let t = 1; t < chain.length; t++) {
          faces.push({ tri: [t <= g ? A : B, chain[t - 1], chain[t]], part });
        }
        faces.push({ tri: [A, chain[g], B], part });
      }
    }
  }
  return faces;
}
