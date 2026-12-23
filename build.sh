#!/usr/bin/env bash
set -euo pipefail
# Build native PengVIn port of Real Car Logos (Linux x86-64, ABI v1.4)
# Requires: g++ (C++17), zlib
cd "$(dirname "$0")"
mkdir -p build
g++ -std=c++17 -O2 -Wall -Wextra -fPIC -shared \
  -Iinclude \
  src/real_car_logos.cpp \
  -lz -ldl -pthread \
  -o build/real-car-logos.so
echo "built: build/real-car-logos.so"
