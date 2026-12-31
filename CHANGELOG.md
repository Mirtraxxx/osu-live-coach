# Changelog

## v0.1.3-beta (2026-12-30)

- Redesigned the **Beatmap Editor** in the Lazer theme combining `osu!stable` floating-tile ergonomics with the app's cohesive dark Plum/Purple/Pink palette: full-bleed beatmap background, larger centered playfield, compact floating tool/toggle/sample/snap tiles with accurate hotkey badges, floating beatmap title pill, compact top/timeline/bottom bars with colored `BeatDivisor` ticks, crisp `9pt`/`15pt` typography across all panels/popups, and hidden global toolbar/build watermark.
- Expanded Editor drag-and-drop background image support to `.webp` and `.bmp` (alongside `.jpg`/`.jpeg`/`.png`) with automatic copy into the map folder, live background reload, and confirmation toast.
- Fixed **Multiplayer** map-pick click leaks, `!mp abort` black screen, and custom mods UI/sync in multiplayer rooms.
- Tracked played maps in **Recently Played** during multiplayer sessions and polished room state sync.
- Guarded the global top toolbar, spectating, user stats, lobby, and invite links during multiplayer gameplay/rooms.

## v0.1.2-beta (2026-12-29)

- Redesigned **Mod Select** in the Lazer theme: hexagonal mod icons in slanted rows, a **speed ring** from 0.5x to 2.5x that pulses with the music, **speed presets** (click to use, right-click to remove, `+` to save), and CS/AR/OD/HP boxes you can drag (right-click to reset). It has its own backdrop, separate from Song Select.
- Fixed the Lazer main menu repeating the hover sound non-stop while the mouse rested on a button.
- The Lazer main menu now stays open when idle instead of closing by itself.
- `F1` now opens Mod Select in multiplayer rooms while the room's chat is focused.
- Refined the Lazer results screen and Song Select, and made drawing lighter in DirectX 11.
- Updates now install in the background without freezing the game, skip unchanged files, and are a smaller download.

## v0.1.1-beta (2026-12-29)

- Improved Song Select responsiveness and audio loading speed: prioritized audio (`Sound`/`Shader`/`Font`) ahead of beatmap cover image decoding (`Lane::Background`), cancelled superseded preview audio loads immediately when switching maps quickly, paused card cover requests during fast carousel scrolling, and loaded the selected map's main background immediately.
- Eliminated the freeze when clicking Quit mid-play and reduced UI micro-stutters: skipped synchronous main-thread `loadDifficultyHitObjects()` + `calculateStarDiffForHitObjects()` on incomplete Quit plays (reusing cached star/pp info while keeping full calculation on completed plays), removed duplicate `selectBeatmap()` / `playPreviewMusic()` work when returning to Song Select, paced 1080p/4K image uploads to 1 per frame, cached `roundedshear` shader lookups without per-draw locks, and moved DrunkDeer writes to the background lane.
- Fixed Lazer **Mod Select** opening mis-sized/clipped on first open: override slider labels (`CS`, `AR`, `OD`, `HP`, `Speed/BPM multiplier`) now compute their text before layout and stay right-aligned inside the panel when sliders or maps change.
- Split **F9 Dashboard** and **F8 Chat** vertically in the Lazer theme so both can stay open simultaneously without overlapping, with clickable focus switching between the dashboard search bar and chat input.
- Removed the duplicate `collector` button from the Lazer `play` submenu (leaving `back | solo | multi`) and kept Lazer main menu animations active while hovering over the top toolbar.

## v0.1.0-beta (2026-12-29)

- Fixed Spectator mode stalling every ~1 second with "Waiting for live frames...": removed the 1000ms buffer cap, scaled spectator buffering and catch-up limits by the active speed multiplier (including DT/HT), sped up spectator frame broadcasts (0.5s) and HTTP polling (0.4s), and prevented false kicks back to the Spectator lobby on momentary underruns or pause/multiplayer actions.
- Synced full custom mods in Spectator mode on desgracadaoosu.games (exact custom speed like 1.1x/1.4x, AR/CS/OD/HP overrides, AR/OD locks, and experimental mods) so spectated custom-speed plays no longer fall back to full 1.5x DT or default map difficulty.
- Rebuilt the Lazer top toolbar and Main Menu buttons with official `osu-resources` icons, real player avatar, Carmine active highlights, 2-line tooltips with hotkey pills, and fixed Chat/Dashboard clicks.
- Added Lazer toolbar overlays matching osu!lazer:
  - **Now Playing** mini-player (beatmap background, title/artist, Shuffle/Loop, Prev/Play-Pause/Next, Playlist, and yellow seekable progress bar).
  - **Profile** popover (avatar, country badge, rank/pp, map background, and quick account/profile actions).
  - **Notifications** slide-out drawer with unread badge and 1:1 `UpdateManager` clickable top-right/drawer update notifications (replacing the legacy bottom update button in the Lazer theme).
- Upgraded the **F9 Dashboard (`Currently Online`)** with Card/Grid and List view toggle, centered beatmap backgrounds in both modes, direct **Spectate** button on every card, country badges, `BlueLighter` rank color, and live RichPresence activity updates (Song Select browsing, Spectating player + map, Watching replays, Paused map title, and Multiplayer lobby).
- Fixed Lazer font scaling, header layout, and Plum palette in **osu!Collector**.

## v0.0.9-beta (2026-12-24)

- Redesigned the Lazer results screen after osu!lazer's new results: grade ring, pp breakdown, statistics, local and online ranking, and an **Open Studio** button.
- Added automatic skin switching by mod: pick a skin for DT/NC, HT, FL, EZ, HR or HD in *Options > Skin*.
- The experimental mods panel in Mod Select now starts closed and slides away by itself; hover the left edge to open it.
- Fixed a crash when changing skins, and your score not being highlighted in the ranking when its replay was loaded from disk.

## v0.0.8-beta (2026-12-23)

- Cleaned up Lazer scoreboard mod tags: omitted redundant `1.5×`/`0.75×` speed labels when `DT`/`NC`/`HT`/`DC` is already shown and made room to fit 5+ mods cleanly before collapsing.
- Kept your chosen Song Select sort method locked when switching grouping categories (*Recently Played*, *Collections*, *By Difficulty*, etc.).
- Added custom **Speed presets** to Mod Select under the Speed/BPM multiplier slider (save up to 12 custom speed buttons across sessions).
- Improved Studio practice slices: jumping to a miss moves the slice window onto that miss, added a **Full Map** button, and DT replays now open at `1.40×` with DT-friendly quick speed presets (`1.40× / 1.45× / 1.50×`).
- Added **Similar map** buttons in Song Select and Multiplayer rooms, **Save to collection** for all players in Multiplayer rooms, scoreboard hover scroll-back to the selected map, and prevented accidental song card clicks after drag-scrolling.
- Restyled the Multiplayer Results table as Lazer scoreboard cards anchored cleanly beside the results card, tightened the Multiplayer room middle column, and refined Lazer icons/anti-aliasing.

## v0.0.7-beta (2026-12-20)

- Redesigned Lazer Multiplayer screens to match official osu!lazer (`OverlayColourScheme.Plum`):
  - **Lounge:** rounded plum room cards, `Multiplayer · Lounge` breadcrumb, purple `Create room` button with triangle accents, search bar, working filters (`Show in-progress rooms`, `Privacy setting`, `State`), status pills (`Open`, `Open (Private)` with corner lock ribbon, `Playing`), high-contrast privacy chips, and a collapsible `#lobby` chat toggle.
  - **Room:** full-width rounded beatmap banner, 3-column layout (`Participants` with slim plum scrollbar gutter and state bars, `Beatmap` with `Select map` / `Download maps` / `Select mods [F1]`, and real `Chat` embedded on the right), toggleable host `Room settings` (`Change settings` / `Done`, rounded `Room name` input, `Change password`, `Win condition`, pink `Freemod` switch), and footer (`Invite players`, `Ready!` / `Start game`, framed `Pause`).
- Fixed the Lazer Room middle column so it stays locked in place when everything fits and scrolls/clips the beatmap card together with its buttons on small windows.
- Matched `Room name` label/textbox and embedded `Chat` scaling cleanly across 1080p and 720p while keeping the Neomod theme untouched.
- Polished the Lazer Song Select scoreboard: wider translucent rows stacked vertically with matching `/` slant, full-height flush grade caps, richer rank colors, centered dark pill behind recent-play age tags, and a dedicated non-overlapping Personal Best card with teal left accent.
- Added the Lazer `dashboard` (F9) online player overlay and bottom `chat` (F8) drawer with vertical Plum channel sidebar, plus a compact unclipped `osu!` footer badge and anti-aliasing on the slanted Song Select info panel.
- Added mod-aware star ratings across Song Select cards and Results, sharper `36pt` Torus fonts, `By Difficulty` sort syncing with a visible `Sort` dropdown, case-insensitive multi-filter search aliases (`sr`, `mapper`, `drain`), and empty-lane left/right drag scrolling on Song Select.

## v0.0.6-beta (2026-12-19)

- Polished the Lazer Song Select: left-aligned 3-layer sheared scoreboard cards with subtle fade-out age tags on the right, sheared group tabs matching the teal/blue palette, and anti-aliasing across the main menu, map cards, search icon, and group markers.
- Enlarged the Lazer pause menu buttons (`Continue`, `Retry`, `Quit`) to be ~3x wider and easier to click.
- Fixed Song Select right-click drag scrolling in the Lazer theme so dragging works both beside the list and over beatmap cards (while a quick right-click still opens the context menu).
- Restyled the Studio and Multiplayer lobby/room screens with the shared Lazer Song Select palette, typography, and sheared translucent cards.
- Fixed Studio replay slider circle alignment (matching the visible slider body instead of shadow bounds) and updated `SESSION & HABITS` to read saved per-map baselines when opening older replays.
- Fixed Lazer Settings panel scrolling/fitting and routed Lazer results footer actions outside the scrolling panel.
- Added the Lazer animation/layout foundation (`LazerDrawable`, flow grid, scroll containers, transform tracking, and pointer-routing fixes).

## v0.0.5-beta

- Reworked the Lazer theme (by Mirtrax): song select carousel, beatmap info wedge, search box and score cards, mod select, results screen footer with a local score list.
- Restyled multiplayer in the Lazer theme: lobby, room player cards, match settings panel and ready counter; the end-of-match comparison stays on the results screen.
- Practice slices start with a clean lead-in and restart the score on every loop; practice plays are not submitted.
- Added coach habit tracking (mid-map retries), Studio replay/audio sync improvements and the `CoachFeaturesTest` sanity test.
- Lazer main menu: Enter / P activates the menu.
- Repository cleanup: live-coach tools moved to `tools/live-coach/`, personal reports removed, README and AGENTS added.

## v0.0.4-beta (2026-12-18)

- Added the Global (osu!live) zero-auth leaderboard under Global with official player avatars.
- Loved maps give pp on desgracadaoosu.games.
- Reconnects automatically when the connection to the server is lost.

## v0.0.3-beta

- Added the optional Lazer theme with live switching in Settings and retained the Neomod theme as the default.
- Added automatic download retries through Mirria and Nekoha when the selected beatmap source fails.
- Validated the exact difficulty version before installing a beatmap for spectating or multiplayer.
- Displayed the room host and synchronized custom speed and difficulty settings on desgracadaoosu.games.
- Saved and submitted eligible completed multiplayer plays through the standard score pipeline.
- Enforced mutual exclusivity for contradictory mods (`EZ`/`HR`, `DT`/`HT`, `NF`/`SD`/`PF`/`RX`/`AP`/`SO`/`Auto`) in `ModSelector`.
- Added an end-of-match Multiplayer Results comparison table on the Ranking Screen (in both Neomod and Lazer themes).

## v0.0.2-beta (2026-12-17)

### Added
- **New App & Discord Icon (`D!` Neon Pro):** multi-resolution Windows icon (`16px`–`256px`) embedded into `neomod.exe` (exe, taskbar, shortcut) and displayed in Discord Rich Presence, while keeping the original Main Menu logo intact.
- **Discord Rich Presence server tag:** displays `neomod - <server>` (e.g., `neomod - desgracadaoosu.games`) while connected.
- **In-Game Admin & Nominator Right-Click Menus (strictly permission-gated):**
  - Right-click an online player -> **Manage permissions** (visible only to `Moderator`, `Administrator`, or `Developer`; role toggles restricted to `Developer`, `Restrict/Unrestrict` to `Administrator+`, `Silence/Unsilence` to `Moderator+`).
  - Right-click an online beatmap -> **Manage ranked status** (visible only to `Nominator`, `Moderator`, `Administrator`, or `Developer`; sends `/np` + `!map <rank|love|unrank> <map|set>` via `BanchoBot` and refreshes the leaderboard).
- **HUD Average Frametime Option (`hud_fps_avg_frametime`):** **Show average frametime (ms)** checkbox under *Options -> Graphics* (McOsu-style `1000 / FPS`, toggleable back to worst-frame readout anytime).
- **Beatmap Ranked-Status Badge & Leaderboard Messages:** Song Select online leaderboards now display a color-coded status badge (`RANKED`, `APPROVED`, `QUALIFIED`, `LOVED`, `UNRANKED`, `OUTDATED`, `NOT SUBMITTED`) above the score list and accurate empty-state text (`Beatmap is not ranked`, `Beatmap not submitted`, `Beatmap needs update`) instead of always showing `No records set`.

### Fixed
- **Exclusive vs. Borderless Fullscreen:** `Borderless Windowed Fullscreen` now genuinely toggles between native Exclusive Fullscreen (`SDL_GetClosestFullscreenDisplayMode`) and Borderless Desktop Fullscreen in both directions immediately.
- **DrunkDeer Windows 11 Stability:** isolated `setupapi.dll` / `hid.dll` discovery into `neomod_gamma.exe --find-drunkdeer` so `neomod.exe` never loads those system DLLs alongside `mimalloc-redirect.dll`, keeping full analog depth support without heap-corruption crashes.
- **Spectator overhaul (osu!lazer-style):** stays on the Spectator lobby screen (with beatmap background & live status) while the player is in Song Select / AFK / Results instead of entering a black gameplay screen, fast-starts on the first frame bundle (including mid-play joins), displays a top `"Watching <player> play <map> live"` banner and crisp buffering/paused progress card (visible even with 100% background dim and `draw_hud 0`), shows real spectator usernames + join/leave toasts for the spectated player, and clarifies beatmap version mismatches.
- **Multiplayer invites & intro skip:** added an **Invite players** button directly inside multiplayer rooms, enabled **Invite to game** in the `F8`/`F9` user context menu, implemented incoming `INP_ROOM_INVITE` handling (+ fixed `OUTP_MATCH_INVITE = 87`), and fixed Space/Enter/Skip-button intro skipping in multiplayer matches with `"Waiting for players to skip..."` HUD feedback.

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
