# Real Car Logos — Native PengVIn Port (Linux x86-64)

Native Linux (`x86-64`) PengVIn port (ABI `1.6+`) of **Real Car Logos (v2.1)** by **robin00795**: [github.com/robin00795/gta6-real-car-logos](https://github.com/robin00795/gta6-real-car-logos).

The original mod, badges, vehicle names, `.carpatch` format, and design belong to **robin00795**. This repository contains only the native Linux/PengVIn loader written in C++17 (wrapped in a minimal Cargo `cdylib` so only `pengvin_mod_entry` is exported).

Replaces fictional vehicle badges with real-world brand badges and real vehicle names across **168 vehicles** (cars, motorbikes, quads, **148 steering wheels**) plus **~600 truck, van, bus, and work-vehicle liveries** in all **13 languages** — traffic vehicles included — with **zero title files modified on disk**.

![Whole Cars Comparison](docs/images/1-whole-cars.jpg)

## Screenshots

| | |
|---|---|
| ![Jaguar XE SV Project 8](docs/images/jaguar-xe-sv-rear.jpg) | ![Corvette 64](docs/images/5-corvette-64.jpg) |
| ![Ducati Panigale V2](docs/images/ducati-panigale-v2.jpg) | ![Harley-Davidson Night Rod](docs/images/harley-davidson-night-rod.jpg) |
| ![Chrysler 300C](docs/images/chrysler-300c-rear.jpg) | ![Mercedes-AMG](docs/images/mercedes-amg-rear.jpg) |

## Requirements

- Linux `x86-64` with **PengVIn** (ABI `1.6+`; tested on Stable `0.3.2` and Unstable/Nightly)
- Title build `1.0.2.1` (`0x6af783d4`), offline only
- ~3 GB free space for the generated `.carpatch` files

## Install

### Option A — PengVIn Mod Browser (Recommended, 100% Automatic)

1. Open **PengVIn Launcher → Mods → Sources** and add:
   `https://github.com/RaulKong878/gta6-real-car-logos-pengvin`
2. Click **Install** on **Real Car Logos** and enable it.
3. Launch the game — PengVIn downloads `logos.pak` automatically from upstream, and the mod generates (and updates) all 41 `.carpatch` files in parallel from your own copy of the title into `~/.local/share/PengVIn/mods/.pengvin/data/real-car-logos/carswap/` (~3 GB free required).

### Option B — Manual Release Archive

1. Download `real-car-logos-pengvin-v2.1.0-linux-x86_64-pengvin.tar.gz` from [Releases](https://github.com/RaulKong878/gta6-real-car-logos-pengvin/releases/latest).
2. Extract into `~/.local/share/PengVIn/mods/`:
   ```bash
   mkdir -p ~/.local/share/PengVIn/mods
   tar -xzf real-car-logos-pengvin-v2.1.0-linux-x86_64-pengvin.tar.gz -C ~/.local/share/PengVIn/mods/
   ```
3. Generate and place the 41 `.carpatch` files into:
   `~/.local/share/PengVIn/mods/.pengvin/data/real-car-logos/carswap/`

## Generating the `.carpatch` Files on Linux

The `.carpatch` files are generated from your own copy of the title and are not redistributed here:

1. Download `Vrais-Logos-Voitures-2.1.zip` from [robin00795/gta6-real-car-logos Releases](https://github.com/robin00795/gta6-real-car-logos/releases/latest) and extract `logos.pak`.
2. Build the upstream Rust exporter natively on Linux:
   ```bash
   git clone https://github.com/robin00795/gta6-real-car-logos.git
   cd gta6-real-car-logos/src/installer
   cargo build --release
   ```
3. Export the 41 `.carpatch` files directly into PengVIn's persistent data folder:
   ```bash
   mkdir -p ~/.local/share/PengVIn/mods/.pengvin/data/real-car-logos/carswap
   ./target/release/logos-installeur --exporter "<title folder>" "<path/to/logos.pak>" ~/.local/share/PengVIn/mods/.pengvin/data/real-car-logos/carswap
   ```

### Optional Ford Raptor grille and tailgate badges

After the first launch, close the game. With Deno 2 installed, run the following
from this source checkout in Bash. This rebuilds the FORD lettering on the
Caracara 4x4 across eight meshes. It preserves the existing paint and materials.
The loader and automatic installer do not require Deno.

![Mesh preview of the grille (top) and tailgate (bottom)](docs/images/raptor-badges.png)

```bash
pickup="$HOME/.local/share/PengVIn/mods/.pengvin/data/real-car-logos/carswap/marques_pickup.carpatch"
deno run --allow-read="$pickup" --allow-write="$pickup.new" \
  scripts/raptor/main.js "$pickup" "$pickup.new" &&
  ln -- "$pickup" "$pickup.original" &&
  mv -- "$pickup.new" "$pickup"
```

The tool accepts only the exact unmodified v2.1 pickup cache it was tested with.
It verifies the input SHA-256 and checks all six recompressed streams before
creating a new file. The commands keep the original as a hard link and stop if
either auxiliary path already exists. Do not rename a partial output after an error.

To restore the backup with the game closed, run `mv -- "$pickup.original" "$pickup"`
in the same shell. If an update regenerates the cache, keep the new version.
Reapply only to a compatible cache and move old backups aside first.

Run the geometry tests without any game files using
`deno test --allow-read=scripts/raptor scripts/raptor`.

## Build from Source

```bash
# Requires: Rust toolchain (cargo/rustc), g++ (C++17), zlib-dev
cargo build --release --locked
```

The output `target/release/libreal_car_logos.so` exports only `pengvin_mod_entry`. Use `./scripts/package.sh` to produce the release tarball in `dist/`.

## Known Limits & Conflicts

- Overlapping mods: `real-car-names`, `real-florida-overhaul`, or any mod modifying the same vehicle badges/names.
- Turns off the archive signature check in memory (only for build `1.0.2.1` with timestamp `0x6af783d4`).
- Some damaged panels revert to the old badge after a crash; distant LODs may show simplified text; dialogue/mission text keeps original names.

## Credits

- **Original mod, badges, names & design:** [robin00795](https://github.com/robin00795/gta6-real-car-logos) (`v2.1`)
- **Native Linux / PengVIn port:** RaulKong878
- Upstream credits: [CREDITS.txt](CREDITS.txt). Free fan-made mod; names and logos belong to their respective owners.

<!-- portwatch-verify-zectbqtmlwhl -->
