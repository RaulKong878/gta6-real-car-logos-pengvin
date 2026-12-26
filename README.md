# Real Car Logos — GTA VI (Native PengVIn Port, Linux)

| Platform | PengVIn ABI | Upstream | Vehicles | Languages | Data files |
|---|---|---|---|---|---|
| Linux x86-64 (native, no Proton) | v1.4+ | `robin00795` v1.9 | 168 + 148 steering wheels | 13 | 39 `.carpatch` |


**Native Linux (x86-64) port for PengVIn (ABI v1.4+, using ABI 1.6 title-path APIs when available)** of the official mod **Real Car Logos for GTA VI (v1.9)** by **robin00795**: [github.com/robin00795/gta6-real-car-logos](https://github.com/robin00795/gta6-real-car-logos).

The original mod, all badges, vehicle names, `.carpatch` data, concept and design belong to **robin00795**. This repository contains only the native Linux/PengVIn loader port, written in C++17 for Linux x86-64.

Replaces GTA VI's fictional car badges with real-world brand badges and real vehicle names across **168 vehicles** (cars, motorbikes, quads, steering wheels) in all 13 game languages — including traffic vehicles.

![Jaguar XE SV Project 8](docs/images/jaguar-xe-sv-rear.jpg)

## What it does

- Real badges on cars: Ford, Chevrolet, Porsche, Lamborghini, BMW, Mercedes, Cadillac, Rolls-Royce and more (traffic cars too).
- Real badges on 148 steering wheels, and real names/logos on wheels, brake calipers, seats and moulded texts.
- Motorbikes and quads: Ducati, BMW, Honda, Yamaha, KTM, Suzuki, Harley-Davidson, Vespa and Can-Am, on every livery.
- 168 vehicles show their real name, in the 13 game languages.
- **No game files modified** — all 39 `.carpatch` files are applied in memory via PengVIn's native FileWatcher & DirectStorage VFS override APIs.

## Screenshots

| | |
|---|---|
| ![Ducati Panigale V2](docs/images/ducati-panigale-v2.jpg) | ![Harley-Davidson Night Rod](docs/images/harley-davidson-night-rod.jpg) |
| ![Chrysler 300C](docs/images/chrysler-300c-rear.jpg) | ![Mercedes-AMG](docs/images/mercedes-amg-rear.jpg) |
| ![Range Rover Sport](docs/images/range-rover-sport-rear.jpg) | ![Chrysler 300C steering wheel](docs/images/chrysler-300c-steering-wheel.jpg) |

## Requirements

- GTA VI Xbox build **1.0.2.1** (offline only)
- [PengVIn](https://portwatch-vi.xyz/) launcher on Linux (x86-64), mod ABI v1.4 or newer (stable and unstable/nightly).
- ~3 GB free on the drive of the mod folder

## Install in PengVIn (simple)

### Option A — direct copy (recommended, 2 minutes)

1. Download `real-car-logos-pengvin-v1.9.0-linux-x86_64-pengvin.tar.gz` from the [Releases page](https://github.com/RaulKong878/gta6-real-car-logos-pengvin/releases/latest).
2. Extract it into the PengVIn mods folder:
   ```bash
   mkdir -p ~/.local/share/PengVIn/mods
   tar -xzf real-car-logos-pengvin-v1.9.0-linux-x86_64-pengvin.tar.gz -C ~/.local/share/PengVIn/mods/
   ```
   This creates `~/.local/share/PengVIn/mods/real-car-logos/` with `real-car-logos.so`, `mod.toml` and `icon.png`.
3. Add the 39 `.carpatch` data files (see below) into PengVIn's **mod data** folder (kept across mod updates; the install folder is replaced on update):
   `~/.local/share/PengVIn/mods/.pengvin/data/real-car-logos/carswap/`
4. Open PengVIn Launcher → **Mods** and make sure **Real Car Logos** is enabled (or keep `enabled = true` in `mod.toml`). Launch the game through PengVIn.

Final layout:

```text
~/.local/share/PengVIn/mods/real-car-logos/        (install; replaced on updates)
├── real-car-logos.so
├── mod.toml
└── icon.png

~/.local/share/PengVIn/mods/.pengvin/data/real-car-logos/carswap/   (your data; kept across updates)
├── logos_planches.carpatch
├── logos_stickers_0.carpatch
├── marques_*.carpatch
└── noms_*.carpatch   (39 files total)
```

### Option B — add this repo in PengVIn Mod Browser

1. Open **PengVIn Launcher** (`pengvin gui`).
2. Go to the **Mod Browser** / mod sources.
3. Add this GitHub repository as a source:
   `https://github.com/RaulKong878/gta6-real-car-logos-pengvin`
4. Install/refresh from the catalog, then do step 3 from Option A (place the `carswap/` `.carpatch` files in `~/.local/share/PengVIn/mods/.pengvin/data/real-car-logos/carswap/`). The `.carpatch` data is not redistributed here because it is generated from your own game copy.

### Getting the `.carpatch` files (required)

This repo ships the **native Linux loader** (`.so`) + source. The 39 `.carpatch` data files come from upstream and must be produced from **your own** GTA VI copy (they are not redistributed here):

1. Download upstream v1.9: https://github.com/robin00795/gta6-real-car-logos/releases/latest (`Vrais-Logos-Voitures-1.9.zip`).
2. Generate `carswap/` from your own GTA VI (Xbox build 1.0.2.1) copy.

**Linux (upstream exporter, builds on Linux):**
```bash
git clone https://github.com/robin00795/gta6-real-car-logos.git
cd gta6-real-car-logos
cargo build --release --manifest-path src/installer/Cargo.toml
# output: src/installer/target/release/exporter
mkdir -p out/carswap
./src/installer/target/release/exporter "/path/to/GTAVI" ./logos.pak ./out
cp -a out/carswap/. ~/.local/share/PengVIn/mods/.pengvin/data/real-car-logos/carswap/
```
Use the real path to your title folder (the one that contains `levels.rpf` / game files). `logos.pak` is only included in the upstream release zip (download it from the upstream Releases page); the exporter is built with `cargo build --release` in `src/installer` (`./build/build-exporter.sh` and `./build/exporter` do not exist upstream).

**Windows (upstream installer):** run the upstream installer against your own title copy to generate `carswap/`, then copy that `carswap/` folder to `~/.local/share/PengVIn/mods/.pengvin/data/real-car-logos/carswap/` on Linux.

Upstream credits/license/vehicle list apply to the data: https://github.com/robin00795/gta6-real-car-logos

## Build from source

```bash
# deps: g++ (C++17), zlib
./build.sh
# output: build/real-car-logos.so
bash tests/test-abi-compat.sh
# smoke-tests the packaged/native and standalone loaders against ABI 1.4, 1.6 and 1.8
```

The module exports `pengvin_mod_entry` and requires only the PengVIn mod ABI v1.4 baseline. It watches archive opens/reads via `world.watch_files` and serves patched byte ranges through `world.register_vfs_override` / read hooks — same carpatch v2 format as upstream. For ABI 1.6+ it prefers host-provided `title_dir` and `session.to_host_path`; on older hosts it falls back to `$HOME/Games/GTAVI` without embedding a username or fixed absolute home path in the binary.

## How the port works

- Parses upstream `.carpatch` v2 files (magic `CARPATCH`, version 2, 39 files covering logos, marques, vehicle names in 13 languages).
- Reads `.carpatch` data from PengVIn mod data dir (`host.data_dir()/carswap`), so generated data survives mod updates.
- Resolves title archive paths through `host.session.to_host_path` / `host.title_dir` when those ABI 1.6 fields are present; on older hosts, uses the runtime `$HOME/Games/GTAVI` fallback and matches archive basenames. No user-specific absolute path is embedded in the binary.
- Registers a PengVIn file watcher and VFS overrides so reads against matching archives return patched bytes in memory. No game file is written.
- Signature handling: for build 1.0.2.1 only (`title_timestamp 0x6af783d4`), stages the archive signature-check patch in memory when a patch requires it. Other builds are refused for that patch.
- Defensive loading: caps part count before reserve, bounds-checks fields, and skips a malformed `.carpatch` file individually (logs the reason) instead of disabling the whole mod.

## Notes

- Turns off the archive signature check **in memory only** (no game file written), and only for GTA VI Xbox build 1.0.2.1.
- Overlaps/conflicts with other mods touching the same vehicle badges/names: **`real-car-names`**, **`real-florida-overhaul`**, and similar car-badge/vehicle-name mods.
- Put `.carpatch` data in `~/.local/share/PengVIn/mods/.pengvin/data/real-car-logos/carswap/` so it survives mod updates.

## Known limits (inherited from upstream)

- Some damaged panels revert to the old badge after a crash.
- Apart from the three Peterbilt trucks, trucks and motorhomes are not done yet.
- A few cars still have an old model name somewhere; distant LODs may keep the old simplified text.
- Dialogue, mission texts and descriptions keep the original names.
- Another carswap mod touching the same cars may conflict (`real-car-names`, `real-florida-overhaul`, etc.).
- If nothing shows in game, check the PengVIn/mod log for `real-car-logos` lines and confirm the `.carpatch` files are in `~/.local/share/PengVIn/mods/.pengvin/data/real-car-logos/carswap/`.

## Links

- PortWatch listing: https://portwatch-vi.xyz/mods/#real-car-logos-pengvin-native-linux-port
- Official PengVIn catalog PR: https://git.gtahub.st/pengvin-community/pengvin-community-mods/pulls/149
- Upstream source: https://github.com/robin00795/gta6-real-car-logos
- Releases: https://github.com/RaulKong878/gta6-real-car-logos-pengvin/releases

## Upstream permission / license status

- Upstream repo currently declares **no license** (`license: null` on GitHub at the time of this port) and the original mod/data/assets are by **robin00795**.
- This repo contains the **Linux/PengVIn loader port** (MIT-licensed source files authored for this port) and does **not** redistribute the 39 `.carpatch` data files (users generate them from their own copy with the upstream tool).
- Because the loader is derived from upstream `carswap.c` and the repo reuses upstream icon/screenshots for documentation, **written permission from robin00795 is required by PengVIn catalog CONTRIBUTING §5** and is being requested/linked in the catalog PR thread.

## Credits

- **Official original mod, data & design: robin00795** — https://github.com/robin00795/gta6-real-car-logos (v1.9)
- **Native Linux / PengVIn (ABI v1.4) port:** RaulKong878
- Upstream credits: see [CREDITS.txt in the upstream release](https://github.com/robin00795/gta6-real-car-logos/blob/main/paquet/CREDITS.txt). Names and logos belong to their owners.

Free fan-made mod, not affiliated with Rockstar Games, Take-Two, or the brands shown. Offline only.

<!-- portwatch-verify-zectbqtmlwhl -->
