import { mix, sub as diff } from "./geometry.js";
export const cross = (a, b) =>
  [1, 2, 0].map((i) => a[i] * b[(i + 1) % 3] - b[i] * a[(i + 1) % 3]);
export const normal = ([a, b, c]) => cross(diff(b, a), diff(c, a));
function area(f) {
  return Math.hypot(...normal(f.tri));
}

// A boundary split adds one triangle. Splitting a face at its centroid
// adds two. This lets each meshlet keep the original triangle count.
function addOne(faces) {
  const ed = new Map(), ids = new Map();
  for (const f of faces) {
    for (const v of f.tri) if (!ids.has(v)) ids.set(v, ids.size);
  }
  for (const [i, { tri }] of faces.entries()) {
    for (let j = 0; j < 3; j++) {
      const a = tri[j],
        b = tri[(j + 1) % 3],
        l = Math.hypot(...diff(a, b)),
        k = [ids.get(a), ids.get(b)].sort().join(",");
      ed.set(k, ed.has(k) ? null : { i, j, l, a, b });
    }
  }
  const { i, j, a, b } =
    [...ed.values()].filter(Boolean).sort((x, y) => y.l - x.l)[0];
  const { tri, part } = faces[i], c = tri[(j + 2) % 3], d = mix(a, b, 0.5);
  faces.splice(i, 1, { part, tri: [a, d, c] }, { part, tri: [d, b, c] });
}

function refine(faces, n) {
  while (faces.length < n) {
    let at = 0, max = 0;
    for (const [i, f] of faces.entries()) {
      const a = area(f);
      if (a > max) {
        max = a;
        at = i;
      }
    }
    const { part, tri } = faces[at],
      d = mix(mix(tri[0], tri[1], 0.5), tri[2], 1 / 3);
    d.slope = tri.reduce((s, v) => s + (v.slope || 0), 0) / 3;
    faces.splice(
      at,
      1,
      ...tri.map((a, i) => ({ tri: [a, tri[(i + 1) % 3], d], part })),
    );
  }
}

// Partition the ordered faces without exceeding either meshlet budget.
// Reserve a vertex for each centroid still needed to fill a partition.
export function fit(faces, bins) {
  const T = bins.reduce((s, v) => s + v.count, 0);
  if (faces.length > T) return null;
  if ((T - faces.length) % 2) addOne(faces);
  // Refine low density surfaces before chunking so that all tiles get useful faces.
  if (faces.length < T * 0.54) {
    refine(faces, faces.length + 2 * Math.floor((T * 0.54 - faces.length) / 2));
  }
  const dead = new Set();
  function recurse(i, k) {
    if (i >= bins.length) return k === faces.length ? [] : null;
    const key = i + ":" + k;
    if (dead.has(key)) return null;
    const { count, cap } = bins[i], u = new Set(), can = [];
    for (let t = 1; t <= count && k + t <= faces.length; t++) {
      for (const v of faces[k + t - 1].tri) u.add(v);
      if (u.size > cap) break;
      if ((count - t) % 2 === 0 && u.size + (count - t) / 2 <= cap) can.push(t);
    }
    const rest = bins.slice(i + 1).reduce((s, b) => s + b.count, 0),
      need = faces.length - k - rest;
    for (let j = can.length - 1; j >= 0 && can[j] >= need; j--) {
      const t = can[j], result = recurse(i + 1, k + t);
      if (result) return [faces.slice(k, k + t), ...result];
    }
    dead.add(key);
    return null;
  }
  const slices = recurse(0, 0);
  if (!slices) return null;
  slices.forEach((s, i) => refine(s, bins[i].count));
  return slices;
}

// Keep faces and their adjacent rim triangles together when possible.
export function sortFaces(faces) {
  const inside = faces.filter((f) => !f.part),
    other = faces.filter((f) => f.part),
    extra = new Set(other),
    links = new Map();
  for (const f of other) {
    for (const v of f.tri) {
      if (!links.has(v)) links.set(v, []);
      links.get(v).push(f);
    }
  }
  const a = [];
  for (const f of inside) {
    a.push(f);
    for (const v of f.tri) {
      for (const g of links.get(v) || []) {
        if (
          extra.has(g) && g.tri.filter((q) => f.tri.includes(q)).length === 2
        ) {
          extra.delete(g);
          a.push(g);
        }
      }
    }
  }
  return [...a, ...extra];
}
