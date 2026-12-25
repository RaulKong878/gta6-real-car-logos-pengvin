#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SCRATCH="$HOME/.hermes/cache/scratch"
mkdir -p "$SCRATCH"
TMP="$(mktemp -d "$SCRATCH/real-car-logos-abi-tests.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT

"$ROOT/build.sh"
g++ -std=c++17 -O2 -Wall -Wextra -I"$ROOT/include" \
    "$ROOT/tests/abi_compat_smoke.cpp" -ldl -o "$TMP/abi-smoke"
g++ -std=c++17 -O2 -Wall -Wextra -fPIC -shared \
    -I"$ROOT/native/include" "$ROOT/native/src/real_car_logos.cpp" \
    -lz -ldl -pthread -o "$TMP/native-real-car-logos.so"

python3 - "$ROOT" <<'PY'
import json
import pathlib
import sys
import tomllib

root = pathlib.Path(sys.argv[1])
for path in (root / "mod.toml", root / "native/mod.toml"):
    manifest = tomllib.loads(path.read_text(encoding="utf-8"))
    assert manifest["abi"] == "1.4", f"{path}: expected minimum ABI 1.4"
catalog = json.loads((root / "catalog.json").read_text(encoding="utf-8"))
assert catalog["mods"][0]["abi"] == "1.4", "catalog must advertise minimum ABI 1.4"
print("manifest/catalog compatibility metadata passed")
PY

for minor in 4 6 8; do
    "$TMP/abi-smoke" "$ROOT/build/real-car-logos.so" "$minor"
    "$TMP/abi-smoke" "$TMP/native-real-car-logos.so" "$minor"
done
