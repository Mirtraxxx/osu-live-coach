# osu! Live Coach

The game client and its built-in Replay Studio are the main project.

## Play and test

On a configured Windows development PC, double-click
`Start_Mirtrax_Osu_Coach_Client.bat` in the project root. A fresh clone
contains the client modifications only. To play without compiling, download
a Windows build from [Releases](https://github.com/Mirtraxxx/osu-live-coach/releases)
and extract it before running the game.

## Work with the team

Open this folder in your coding assistant and ask it to read [AGENTS.md](AGENTS.md).
Describe the change and test the result with your usual launcher. When ready,
ask it to share your branch. Merge reviewed changes into `main` so everyone
can start their next change from the same version.

- [Client files](neosu_coach_mod/) include the source overlay, patches, assets
  and packaging scripts. The [Windows workflow](.github/workflows/build-neomod-win64.yml)
  shows how to build against the [pinned upstream version](neosu_coach_mod/UPSTREAM_BASE.txt).
- `neosu_client/` is a separate local checkout. Share client changes through
  the overlay and patch. Keep builds, maps and settings local.
- [run_ai_mapper.py](run_ai_mapper.py) stays here for Studio to find.
- [UI prototypes](docs/prototypes/) are design references.

## Optional standalone tools

The game runs independently of these tools. Run each set of tests from
its own folder.

| Folder | Open | Tests |
| --- | --- | --- |
| [Live Coach](tools/live-coach/) | `Start_Osu_Live_Coach.bat` with Python installed | `py -m unittest discover` and `node test_coach_ui.mjs` |
| [Gallop](tools/gallop/) | `gallop_killer.html` | `node test_gallop_logic.mjs` |

Set `OSU_DIR` to your osu! installation if it differs from the Live Coach
server default. The Windows tool launcher stores its cache, file manifest
and uploaded replays in `%LOCALAPPDATA%\OsuLiveCoach`. Before switching,
copy any existing `coach_created_files.json`, `coach_cache.json` and
`coach_uploaded_replays/` there from the old project root. Preserve any
existing files at the destination.

Keep personal reports, screenshots, replays and AI analysis in a private
folder outside the repository. Check the files you share before publishing.
