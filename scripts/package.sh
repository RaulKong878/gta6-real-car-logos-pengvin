#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

cargo build --release --locked

STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT

PKG="$STAGE/real-car-logos"
mkdir -p "$PKG/images"

cp target/release/libreal_car_logos.so "$PKG/real-car-logos.so"
cp package/mod.toml "$PKG/mod.toml"
cp package/icon.png "$PKG/icon.png"
cp package/README.md "$PKG/README.md"
cp package/CREDITS.txt "$PKG/CREDITS.txt"
cp package/LICENSE "$PKG/LICENSE"
cp package/images/*.jpg "$PKG/images/"

mkdir -p dist
TARBALL="dist/real-car-logos-pengvin-v2.1.0-linux-x86_64-pengvin.tar.gz"
tar --sort=name --mtime='UTC 2026-12-27' --owner=0 --group=0 --numeric-owner -czf "$TARBALL" -C "$STAGE" real-car-logos

SHA256="$(sha256sum "$TARBALL" | awk '{print $1}')"
SIZE="$(stat -c '%s' "$TARBALL")"
echo "Tarball: $TARBALL"
echo "SHA-256: $SHA256"
echo "Size:    $SIZE"
