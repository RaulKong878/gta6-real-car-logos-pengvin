# Real Car Logos — GTA VI (Native PengVIn Port, Linux)

| Platform | PengVIn ABI | Upstream | Vehicles | Languages | Data files |
|---|---|---|---|---|---|
| Linux x86-64 (native, no Proton) | v1.4 | `robin00795` v1.9 | 168 + 148 steering wheels | 13 | 39 `.carpatch` |


**Native Linux (x86-64) port for PengVIn (ABI v1.4)** of the official mod **Real Car Logos for GTA VI (v1.9)** by **robin00795**: [github.com/robin00795/gta6-real-car-logos](https://github.com/robin00795/gta6-real-car-logos).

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
- [PengVIn](https://portwatch-vi.xyz/) launcher on Linux (x86-64), ABI v1.4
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
3. Add the 39 `.carpatch` data files (see below) into:
   `~/.local/share/PengVIn/mods/real-car-logos/carswap/`
4. Open PengVIn Launcher → **Mods** and make sure **Real Car Logos** is enabled (or keep `enabled = true` in `mod.toml`). Launch the game through PengVIn.

Final layout:

```text
~/.local/share/PengVIn/mods/real-car-logos/
├── real-car-logos.so
├── mod.toml
├── icon.png
└── carswap/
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
4. Install/refresh from the catalog, then do step 3 from Option A (place the `carswap/` `.carpatch` files next to the installed mod). The `.carpatch` data is not redistributed here because it is generated from your own game copy.

### Getting the `.carpatch` files (required)

This repo ships the **native Linux loader** (`.so`) + source. The 39 `.carpatch` data files come from upstream and must be produced from **your own** GTA VI copy (they are not redistributed here):

1. Download upstream v1.9: https://github.com/robin00795/gta6-real-car-logos/releases/latest (`Vrais-Logos-Voitures-1.9.zip`).
2. Run the upstream installer against your own GTA VI (Xbox build 1.0.2.1) copy to generate the `carswap/` folder.
3. Copy that `carswap/` folder into `~/.local/share/PengVIn/mods/real-car-logos/`.

Upstream credits/license/vehicle list apply to the data: https://github.com/robin00795/gta6-real-car-logos

## Build from source

```bash
# deps: g++ (C++17), zlib
./build.sh
# output: build/real-car-logos.so
```

The module exports `pengvin_mod_entry` and speaks PengVIn ABI v1.4 (`pengvin_mod.h` included). It watches archive opens/reads via `world.watch_files` and serves patched byte ranges through `world.register_vfs_override` / read hooks — same carpatch v2 format as upstream, resolved against the game dir from `~/.config/PengVIn/config.toml`.

## How the port works

- Parses upstream `.carpatch` v2 files (magic `CARPATCH`, version 2, zlib-compressed per-part payloads, 39 files covering logos, marques, vehicle names in 13 languages).
- Resolves target archive paths (Windows paths from the patch → Linux game paths) by matching archive size and basename under the PengVIn game directory.
- Registers a PengVIn file watcher and VFS overrides so reads against matching archives return the patched bytes in memory. No game file is written.
- Signature handling: mirrors upstream behavior (unsigned handling gated by patch flags) through the host memory/patch primitives.

## Known limits (inherited from upstream)

- Some damaged panels revert to the old badge after a crash.
- Apart from the three Peterbilt trucks, trucks and motorhomes are not done yet.
- A few cars still have an old model name somewhere; distant LODs may keep the old simplified text.
- Dialogue, mission texts and descriptions keep the original names.
- Another carswap mod touching the same cars may conflict.
- If nothing shows in game, check the PengVIn/mod log for `real-car-logos` lines.

## Links

- PortWatch listing: https://portwatch-vi.xyz/mods/#real-car-logos-pengvin-native-linux-port
- Official PengVIn catalog PR: https://git.gtahub.st/pengvin-community/pengvin-community-mods/pulls/149
- Releases: https://github.com/RaulKong878/gta6-real-car-logos-pengvin/releases

## Credits

- **Official original mod, data & design: robin00795** — https://github.com/robin00795/gta6-real-car-logos (v1.9)
- **Native Linux / PengVIn (ABI v1.4) port:** RaulKong878
- Upstream credits: see [CREDITS.txt in the upstream release](https://github.com/robin00795/gta6-real-car-logos/blob/main/paquet/CREDITS.txt). Names and logos belong to their owners.

Free fan-made mod, not affiliated with Rockstar Games, Take-Two, or the brands shown. Offline only.

<!-- portwatch-verify-zectbqtmlwhl -->
