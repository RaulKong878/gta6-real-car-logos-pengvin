import assert from "node:assert/strict";
import { generate } from "./geometry.js";
import { fit, normal } from "./packing.js";
import { build, layouts } from "./main.js";

Deno.test("all grille and tailgate letters have nondegenerate faces at every LOD", () => {
  for (const { front, quality } of layouts) {
    const step = [500, 14, 7, front ? 3.65 : 4.55][quality];
    let last = -Infinity;
    for (let letter = 0; letter < 4; letter++) {
      const faces = generate(letter, !front, quality, step);
      const points = faces.flatMap((f) => f.tri);
      const xs = points.map((p) => p[0]);
      assert(Math.min(...xs) > last);
      last = Math.max(...xs);
      assert(faces.some((f) => f.part === 0));
      if (quality === 3) {
        assert(
          points.some((p) => p.slope > 0) && points.some((p) => p.slope < 0),
        );
        assert(new Set(points.map((p) => p[2])).size >= 4);
      }
      for (const { tri } of faces) {
        const area = Math.hypot(...normal(tri));
        assert(Number.isFinite(area) && area > 0);
      }
    }
  }
});

Deno.test("packing respects both local index and triangle budgets", () => {
  const face = { part: 0, tri: [[0, 0, 0], [1, 0, 0], [1, 1, 0]] };
  assert.equal(fit([face], [{ cap: 2, count: 1 }]), null);
  assert.equal(fit([face, face], [{ cap: 3, count: 1 }]), null);
  for (const count of [1, 2, 3, 6]) {
    const [piece] = fit([face], [{ cap: 8, count }]);
    assert.equal(piece.length, count);
    assert(new Set(piece.flatMap((f) => f.tri)).size <= 8);
    const sum = piece.reduce((s, f) => s + normal(f.tri)[2], 0);
    assert(Math.abs(sum - 1) < 1e-9);
  }
});

Deno.test("reject a truncated cache before opening the destination", () => {
  const input = new URL("main.js", import.meta.url);
  assert.throws(() => build(input, "unused"), /Unexpected pickup file size/);
});
