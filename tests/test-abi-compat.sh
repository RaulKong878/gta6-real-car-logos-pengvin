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
allowed = {"name", "version", "author", "description", "library", "requires", "network", "enabled", "abi"}
for path in (root / "mod.toml", root / "native/mod.toml"):
    manifest = tomllib.loads(path.read_text(encoding="utf-8"))
    assert manifest["abi"] == "1.4", f"{path}: expected minimum ABI 1.4"
    assert set(manifest) <= allowed, f"{path}: unsupported mod.toml fields"
catalog = json.loads((root / "catalog.json").read_text(encoding="utf-8"))
entry = next(m for m in catalog["mods"] if m["id"] == "real-car-logos")
assert entry["abi"] == "1.4", "catalog must advertise minimum ABI 1.4"
prebuilt = entry["prebuilt"]
assert prebuilt["repo"] == "RaulKong878/gta6-real-car-logos-pengvin"
assert prebuilt["tag"] == "v1.9.0-pengvin.5"
assert prebuilt["asset"] == "real-car-logos-pengvin-v1.9.0-linux-x86_64-pengvin.tar.gz"
assert "url" not in prebuilt, "do not combine url with an incomplete repo/tag/asset tuple"
assert len(prebuilt["sha256"]) == 64 and prebuilt["size"] > 0
assert "\\n" not in entry["description"], "catalog description should contain real line breaks, not escaped backslash-n text"
print("manifest/catalog compatibility metadata passed")
PY

g++ -std=c++17 -O2 -Wall -Wextra -I"$ROOT/include" "$ROOT/test_host.cpp" \
    "$TMP/native-real-car-logos.so" -ldl -lz -o "$TMP/test_host"
"$TMP/test_host" >/dev/null
"$TMP/test_host" zero >/dev/null

for minor in 4 6 8; do
    "$TMP/abi-smoke" "$ROOT/build/real-car-logos.so" "$minor"
    "$TMP/abi-smoke" "$TMP/native-real-car-logos.so" "$minor"
done
