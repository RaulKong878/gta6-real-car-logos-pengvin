# Real Car Logos

Replaces the fictional vehicle badges with real-world brand badges and real vehicle names across **168 vehicles** (cars, motorbikes, quads, and **148 steering wheels**) in all **13 languages** — including traffic vehicles.

- **No title files modified:** all 39 `.carpatch` files are applied in memory via PengVIn's native FileWatcher and DirectStorage VFS override APIs (ABI 1.6+).
- **Offline only:** turns off the archive signature check in memory for title build `1.0.2.1` (`0x6af783d4`).

## Patch Data Setup (Required)

The 39 `.carpatch` files are generated from your own copy of the title (they are not redistributed). Place them in PengVIn's persistent mod data directory so they survive mod updates:

`<PengVIn data dir>/mods/.pengvin/data/real-car-logos/carswap/`

On Linux this is typically `~/.local/share/PengVIn/mods/.pengvin/data/real-car-logos/carswap/`.

To generate them natively on Linux from the upstream `v1.9` release (`Vrais-Logos-Voitures-1.9.zip` containing `logos.pak`):

```bash
git clone https://github.com/robin00795/gta6-real-car-logos.git
cd gta6-real-car-logos/src/installer
cargo build --release
mkdir -p ~/.local/share/PengVIn/mods/.pengvin/data/real-car-logos/carswap
./target/release/logos-installeur --exporter "<title folder>" "<path/to/logos.pak>" ~/.local/share/PengVIn/mods/.pengvin/data/real-car-logos/carswap
```

## Known Limits & Conflicts

- **Overlapping mods:** `real-car-names`, `real-florida-overhaul`, or any mod modifying the same vehicle badges/names may conflict.
- Some damaged panels revert to the old badge after a crash; distant LODs may show simplified text; dialogue/mission text keeps original names.
- Apart from three Peterbilt trucks, trucks and motorhomes are not covered yet.

## Credits

- **Original mod, badges, names & design:** [robin00795](https://github.com/robin00795/gta6-real-car-logos) (`v1.9`)
- **Native Linux / PengVIn port:** RaulKong878
- See `CREDITS.txt` for full upstream credits. Free fan-made mod; names and logos belong to their respective owners.
