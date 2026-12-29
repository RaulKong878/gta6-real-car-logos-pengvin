// Optional post-processing of the locally generated v2.1 pickup cache.
// The byte ranges below are version-specific. Check the entire file before
// decoding any offsets, and never write to the input file.
import assert from "node:assert/strict";
import { createHash } from "node:crypto";
import { deflateSync, inflateSync } from "node:zlib";
import { readFileSync, statSync, writeFileSync } from "node:fs";
import { replaceBadge } from "./mesh.js";

const original =
  "e7e1d71163f732962f607ef1b07eb4defce3b3157de1e4f9226529110f28be4d";
const mesh = (positions, meshOffset, start, end) => ({
  positions,
  meshOffset,
  start,
  end,
});
// Each entry describes the zlib stream in the replacement side of a
// CARPATCH record. Mesh offsets are relative to the inflated payload.
// Quality increases from the distant silhouette (0) to the ribbed face (3).
export const layouts = [
  {
    front: true,
    quality: 0,
    offset: 73335760,
    size: 137309,
    length: 327680,
    meshes: [mesh(96, 265984, 4421, 4547)],
  },
  {
    front: true,
    quality: 3,
    offset: 77294976,
    size: 3825572,
    length: 8323072,
    meshes: [mesh(1980112, 6624432, 18326, 21961)],
  },
  {
    front: true,
    quality: 2,
    offset: 84368880,
    size: 3231072,
    length: 7208960,
    meshes: [
      mesh(1215952, 5570640, 10920, 13783),
      mesh(3275280, 6612480, 4782, 7286),
    ],
  },
  {
    front: false,
    quality: 0,
    offset: 87666224,
    size: 25110,
    length: 65536,
    meshes: [mesh(96, 44640, 651, 766)],
  },
  {
    front: false,
    quality: 3,
    offset: 88161552,
    size: 504658,
    length: 1245184,
    meshes: [mesh(96, 993808, 10183, 12773)],
  },
  {
    front: false,
    quality: 1,
    offset: 89047712,
    size: 445497,
    length: 1245184,
    meshes: [mesh(96, 1007456, 8693, 9588), mesh(566608, 1154112, 4911, 5581)],
  },
];
export function build(input, output) {
  assert.equal(statSync(input).size, 379197600, "Unexpected pickup file size");
  const data = readFileSync(input);
  assert.equal(
    createHash("sha256").update(data).digest("hex"),
    original,
    "Expected the unmodified v2.1 marques_pickup.carpatch. Refusing to patch this file.",
  );
  let triangles = 0;
  for (const layout of layouts) {
    const { offset, size, length, meshes } = layout;
    const stream = data.subarray(offset, offset + size);
    const raw = inflateSync(stream, { maxOutputLength: length });
    assert.equal(raw.length, length);
    for (const block of meshes) triangles += replaceBadge(raw, layout, block);
    const encoded = deflateSync(raw, { level: 9 });
    assert(encoded.length <= size, "Replacement exceeds the original stream");
    stream.fill(0);
    stream.set(encoded);
    assert(
      inflateSync(stream, { maxOutputLength: length }).equals(raw),
      "Round-trip failed",
    );
  }
  assert.equal(triangles, 9900, "Unexpected badge triangle count");
  writeFileSync(output, data, { flag: "wx" });
  return triangles;
}

if (import.meta.main) {
  if (Deno.args.length !== 2) {
    throw new Error("Usage: main.js <original.carpatch> <new-file>");
  }
  console.log(`Rebuilt ${build(...Deno.args)} badge triangles.`);
}
