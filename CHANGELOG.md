# Changelog

## v0.0.1-beta (2026-12-17)

### Added
- **Native 1:1 osu!Collector screen in-game:**
  - Full-width 4-column browse grid with 1★–10★ `difficulty spread` histograms, per-mode counts (`STD`/`TK`/`MN`/`CTB`), mode filter tabs (`All`, `osu!std`, `taiko`, `mania`, `ctb`), uploader rank, and 1-click `+ Add / Merge` without breaking existing local collections.
  - Collection Detail View with side-by-side **Star Rating Spread** and **BPM Spread** histograms, live beatmap search filter (`Filter maps`), live `Owned` vs `Missing` counters, and real **Download Missing** integration powered by the native `BeatmapInstaller`.
- **Automatic GitHub Releases updates:** checks and downloads updates directly from `Mirtraxxx/osu-live-coach` Releases (`latest-version-win-x64.txt` + `DesgracadaoOsu-win64.zip`).
- **Edited-map ranking & coherent PP on `desgracadaoosu.games`:**
  - Supports custom speed (`0.5x`–`2.0x`) and `AR`/`CS`/`OD`/`HP` overrides end-to-end across client and server (`rosu-pp-py` + `neomod-mods` + in-game leaderboard mod badges) while keeping fun/cheat mods protected.
- **In-game version & Changelog entry:** Main Menu version button displays `DesgracadaoOsu! 0.0.1 beta` and opens the in-game `Changelog` with our release notes at the top.

### Fixed
- **AutoGamma crash on Windows 11 (`STATUS_HEAP_CORRUPTION`):** moved GDI gamma ramp calls into a static-linked out-of-process helper (`neomod_gamma.exe`) isolated from `mimalloc-redirect.dll`, keeping AutoGamma active during high-AR gameplay and automatically restoring the monitor gamma on exit.
- **Multiplayer, Spectator, and edited-map gameplay crashes:** fixed gameplay lifecycle hooks, `DrunkDeerAnalog` recording guards, and `CrashHandler` diagnostics.
- **Spectator live mod sync:** switching mods (`+DT`, `+HR`, `+HD`, etc.) while spectating now updates live instead of staying stuck on nomod.
- **SongBrowser carousel preservation:** opening `osu!Collector` directly from the Main Menu now uses `SongBrowser::refreshBeatmaps`, keeping the Singleplayer beatmap carousel fully populated.
