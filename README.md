# Real Car Logos — GTA VI (Native PengVIn Port, Linux)

Native Linux x86-64 port of [robin00795/gta6-real-car-logos](https://github.com/robin00795/gta6-real-car-logos) for [PengVIn](https://radicle.network/nodes/iris.radicle.network/rad:z2K8fticzSEZb5PF9YDFk2GHY3V3b) (ABI v1.4).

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

## Install (PengVIn)

1. Download the release archive for this port (or build it yourself — see below).
2. Create the mod folder: `~/.local/share/PengVIn/mods/real-car-logos/`
3. Copy into it: `real-car-logos.so`, `mod.toml`, `icon.png`, and the `carswap/` directory containing the 39 `.carpatch` files.
4. Make sure `enabled = true` in `mod.toml`, then launch GTA VI through PengVIn.

Your final layout should look like:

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

### Getting the `.carpatch` files

This repo ships the **native Linux loader source** (`.so`). The 39 `.carpatch` data files come from the upstream release and must be generated/obtained from your own copy of the game using the upstream installer (they are not redistributed here). 

- Upstream release (v1.9): https://github.com/robin00795/gta6-real-car-logos/releases/latest — download `Vrais-Logos-Voitures-1.9.zip` and run the upstream installer against your own game copy to produce the `carswap/` folder, then place that `carswap/` folder next to `real-car-logos.so` as shown above.
- The upstream `LICENSE` / credits and vehicle list apply to the data.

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

## Credits

- Original mod & carpatch data: **robin00795** — https://github.com/robin00795/gta6-real-car-logos (v1.9)
- Native Linux / PengVIn port: **RaulKong878**
- Upstream credits: see [CREDITS.txt in the upstream release](https://github.com/robin00795/gta6-real-car-logos/blob/main/paquet/CREDITS.txt). Names and logos belong to their owners.

Free fan-made mod, not affiliated with Rockstar Games, Take-Two, or the brands shown. Offline only.
