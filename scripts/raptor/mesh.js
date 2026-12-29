import { generate, unit } from "./geometry.js";
import { cross, fit, normal, sortFaces } from "./packing.js";
import assert from "node:assert/strict";

// Vertex and triangle offsets in the meshlet table are cumulative.
// Each triangle holds three 7-bit local indices, followed by its meshlet ID.
function readMesh(data, offset) {
  const count = data.readUInt16LE(offset);
  const totalTriangles = data.readUInt32LE(offset + 4);
  const vertices = data.readUInt32LE(offset + 8);
  const triangleBase = offset + 12 + 16 * count;
  const indexBase = triangleBase + 4 * totalTriangles;
  const pieces = [];
  for (let i = 0; i < count; i++) {
    const pos = offset + 16 + 16 * i;
    const v = data.readUInt16LE(pos), t = data.readUInt16LE(pos + 2);
    const endV = i + 1 === count ? vertices : data.readUInt16LE(pos + 16);
    const endT = i + 1 === count ? totalTriangles : data.readUInt16LE(pos + 18);
    assert(endV > v && endV - v <= 128 && endT > t && endT - t <= 128);
    const vertexIds = Array.from(
      { length: endV - v },
      (_, j) => data.readUInt16LE(indexBase + 2 * (v + j)),
    );
    const triangles = Array.from({ length: endT - t }, (_, j) => {
      const word = data.readUInt32LE(triangleBase + 4 * (t + j));
      const corners = [word & 127, (word >> 7) & 127, (word >> 14) & 127];
      assert(corners.every((x) => x < vertexIds.length));
      return corners;
    });
    pieces.push({ i, v, t, vertexIds, triangles });
  }
  return { pieces, triangleBase, indexBase };
}

// The badge occupies the final run of vertices. Use the original X position
// and material byte to keep faces and deeper grille walls in their own pools.
export function replaceBadge(
  b,
  { front, quality },
  { positions: positionBase, meshOffset, start, end },
) {
  const scale = [0, 4, 8].map((j) => b.readFloatLE(positionBase + 16 + j)),
    origin = [0, 4, 8].map((j) => b.readFloatLE(positionBase + j));
  const mesh = readMesh(b, meshOffset);
  const badgePieces = mesh.pieces.filter((m) =>
    m.vertexIds.some((v) => v >= start)
  );
  const attribute = (j, a) =>
    positionBase - 96 + b.readUIntLE(positionBase - 95 + a, 3) * 2 + j * 4;
  const regions = Array.from({ length: end - start }, (_, j) => {
    const x = (front ? -1 : 1) *
      (origin[0] +
        scale[0] * b.readUIntLE(positionBase + 33 + 8 * (start + j), 3));
    const letter = x < -0.32 ? 0 : x < 0 ? 1 : x < 0.31 ? 2 : 3;
    return 2 * letter + Number(b[attribute(start + j, 4) + 3] === 95);
  });

  const triangles = badgePieces.flatMap((m) =>
    m.triangles.map((f, k) => ({
      m,
      k,
      ids: f.map((i) => m.vertexIds[i] - start),
    }))
  ).filter((f) => f.ids.some((v) => v >= 0));
  for (const f of triangles) {
    assert(
      f.ids.every((j) =>
        j >= 0 && j < regions.length && regions[j] === regions[f.ids[0]]
      ),
    );
  }
  // The short rear F needs some triangle slots from O on the near and
  // intermediate meshes. Remap only the local slots, retaining material data.
  const borrowed = !front && quality === 1
    ? triangles.filter((f) => regions[f.ids[0]] === 2).slice(0, 12)
    : [];
  for (let group = 0; group < 8; group++) {
    const letterIndex = group >> 1, side = (group % 2) === 1;
    const bins = badgePieces.map((m) => {
      const facesInBin = triangles.filter((f) =>
        f.m === m &&
        ((!front && quality === 3 && m.i === 91) || borrowed.includes(f)
            ? 0
            : regions[f.ids[0]]) === group
      );
      let locals = [...new Set(facesInBin.flatMap((f) => m.triangles[f.k]))];
      if (
        borrowed.length && borrowed[0].m === m && (group === 0 || group === 2)
      ) {
        const oSlots = [
          ...new Set(
            triangles.filter((f) => f.m === m && regions[f.ids[0]] === 2)
              .flatMap((f) => m.triangles[f.k]),
          ),
        ];
        locals = group === 0
          ? [
            ...locals.filter((i) => !oSlots.includes(i)),
            ...oSlots.slice(0, 14),
          ]
          : oSlots.slice(14);
      }
      return {
        m,
        facesInBin,
        locals,
        cap: locals.length,
        count: facesInBin.length,
      };
    }).filter((v) => v.count);
    if (!bins.length) continue;
    const pool = regions.map((_, j) => j).filter((j) => regions[j] === group);
    const pieces = fitLetter(letterIndex, side, quality, front, bins);
    const frame = localFrame(letterIndex, front);
    const used = attachNormals(pieces, bins, frame, pool.length);
    writePieces({
      b,
      mesh,
      pieces,
      bins,
      pool,
      start,
      world: frame.world,
      attribute,
      positionBase,
      origin,
      scale,
      used,
    });
  }
  return triangles.length;
}

// Increase the pitch only when the original meshlet budgets require it.
function fitLetter(letterIndex, side, quality, front, bins) {
  const pitch = side ? 500 : [500, 14, 7, front ? 3.65 : 4.55][quality];
  for (let step = pitch; step <= 510; step = step * 1.024 + 0.02) {
    const faces = generate(letterIndex, !front, quality, step, side);
    const pieces = fit(sortFaces(faces), bins) ||
      fit(faces.slice().reverse(), bins) ||
      fit(faces.slice(), bins);
    if (pieces) return pieces;
  }
  throw new Error("Letter exceeds meshlet capacity");
}

function localFrame(letterIndex, front) {
  const gap = front ? 15 : 9,
    w = ((front ? 1060 : 1084) - 3 * gap) / 4,
    mid = (letterIndex - 1.5) * (w + gap);
  // Follow the curvature of the grille and the slope of the tailgate.
  const world = ([x, y, z]) => {
    const depth = front
      ? 3126.35 - 0.000167 * (2 * mid * x - mid ** 2 + w * w * 0.25) + z
      : 998.1 + 0.045 * y + z;
    return [
      (front ? -x : x) / 1000,
      (front ? depth : -depth) / 1000,
      ((front ? -96 : 275) - y) * 0.001,
    ];
  };
  const faceNormal = unit(front ? [-0.000334 * mid, 1, 0] : [0, -1, 0.045]);
  const tangent = unit(front ? [1, 0.000334 * mid, 0] : [1, 0, 0]);
  const vertical = unit(cross(tangent, faceNormal)).map((x) =>
    x * (front ? 1 : -1)
  );
  return { world, faceNormal, tangent, vertical, front };
}

function attachNormals(
  pieces,
  bins,
  { world, faceNormal, tangent, vertical, front },
  capacity,
) {
  const nodes = new Map(), groups = [];
  for (const [i, piece] of pieces.entries()) {
    const bin = bins[i], lookup = new Set();
    assert.equal(bin.count, piece.length);
    for (const f of piece) {
      const direction = unit(normal(f.tri.map(world)));
      assert(Number.isFinite(direction[0]));
      f.v = f.tri.map((v) => {
        let node = nodes.get(v);
        if (!node) {
          node = { v, keys: new Map() };
          nodes.set(v, node);
        }
        const key = f.part
          ? direction.map((x) => Math.round(100 * x)).join(":")
          : "flat";
        let k = node.keys.get(key);
        if (!k) {
          const slope = v.slope || 0;
          const N = f.part ? direction : unit(faceNormal.map((v, i) =>
            v +
            slope *
              ((front ? -1 : 1) * 0.38 * tangent[i] - 0.925 * vertical[i])
          ));
          k = {
            node,
            direction: N,
            key,
            bins: new Set(),
            priority: f.part === 0 ? 10 : f.part === 1 ? 4 : 2,
          };
          node.keys.set(key, k);
        }
        k.bins.add(bin);
        lookup.add(node);
        return k;
      });
    }
    bin.space = bin.cap - lookup.size;
    assert(bin.space >= 0);
  }
  // Split normals at hard edges while local and global vertex slots last.
  // Prefer the face and bevels. Blend remaining normals into the first slot.
  let used = nodes.size;
  assert(used <= capacity);
  for (const node of nodes.values()) {
    const keys = [...node.keys.values()].sort((a, b) =>
      b.priority - a.priority
    );
    node.first = keys[0];
    node.first.split = true;
    groups.push(...keys.slice(1));
  }
  for (const k of groups.sort((a, b) => b.priority - a.priority)) {
    if (used < capacity && [...k.bins].every((o) => o.space > 0)) {
      k.split = true;
      used++;
      for (const o of k.bins) o.space--;
    }
  }
  for (const node of nodes.values()) {
    const stuck = [...node.keys.values()].filter((k) => !k.split);
    if (!stuck.length) continue;
    const first = node.first;
    const weight = first.key === "flat" ? 12 : 1;
    first.direction = unit(
      first.direction.map((n, i) =>
        weight * n + stuck.reduce((s, k) => s + k.direction[i], 0)
      ),
    );
  }
  return used;
}

function writePieces(
  {
    b,
    mesh,
    pieces,
    bins,
    pool,
    start,
    world,
    attribute,
    positionBase,
    origin,
    scale,
    used,
  },
) {
  const usedVerts = new Map();
  const write = (k) => {
    const { v } = k.node;
    if (!k.split) k = k.node.first;
    if (usedVerts.has(k)) return usedVerts.get(k);
    const j = pool[usedVerts.size] + start, off = positionBase + 32 + 8 * j;
    usedVerts.set(k, j);
    const xyz = world(v),
      [x, y, z] = xyz.map((v, i) => Math.round((v - origin[i]) / scale[i]));
    assert(
      x >= 0 && x < 16777216 && y >= 0 && y < 16777216 && z >= 0 && z < 65536,
    );
    b.writeUIntLE(x, off + 1, 3);
    b[off] = y & 255;
    b.writeUInt16LE(y >> 8, off + 4);
    b.writeUInt16LE(z, off + 6);
    // Octahedral normals and packed 10-bit tangent components.
    const N = k.direction, den = N.reduce((s, v) => s + Math.abs(v), 0);
    let [a, c, d] = N.map((v) => v / den);
    if (d < 0) {
      [a, c] = [
        (1 - Math.abs(c)) * (a < 0 ? -1 : 1),
        (1 - Math.abs(a)) * (c < 0 ? -1 : 1),
      ];
    }
    const quant = (x) => Math.round((1 + x) * 511.5);
    let T = unit(cross(Math.abs(N[2]) < 0.97 ? [0, 0, 1] : [0, 1, 0], N));
    if (T[0] < 0) T = T.map((x) => -x);
    b.writeUInt32LE(
      (0x80000000 | quant(a) | (quant(c) << 10)) >>> 0,
      attribute(j, 8),
    );
    b.writeUInt32LE(
      (0xc0000000 | quant(T[0]) | (quant(T[1]) << 10) | (quant(T[2]) << 20)) >>>
        0,
      attribute(j, 44),
    );
    return j;
  };
  for (const [i, piece] of pieces.entries()) {
    const { m, facesInBin, locals } = bins[i], ids = new Map();
    for (const [j, f] of piece.entries()) {
      const q = mesh.triangleBase + 4 * (m.t + facesInBin[j].k);
      let bits = b.readUInt32LE(q) & 0xffe00000;
      assert.equal(bits >>> 21, m.i);
      f.v.forEach((v, t) => {
        const index = write(v);
        if (!ids.has(index)) {
          const slot = locals[ids.size];
          assert(slot !== undefined);
          ids.set(index, slot);
          b.writeUInt16LE(index, mesh.indexBase + 2 * (m.v + slot));
        }
        bits |= ids.get(index) << (t * 7);
      });
      b.writeUInt32LE(bits >>> 0, q);
    }
  }
  assert(used === usedVerts.size);
}
