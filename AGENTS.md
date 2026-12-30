# Collaboration workflow

Use this workflow for coding tasks in this project. Handle Git for the user.
An explicit request for a different workflow takes precedence. Questions,
reviews and read-only checks do not require a branch or a commit.

## Keep the project focused on the client

- Start in `neosu_coach_mod/` for game changes. Studio looks up
  `run_ai_mapper.py` from the root. Keep that path stable.
- The standalone browser tools in `tools/` and UI studies in
  `docs/prototypes/` are optional. Run their tests from each tool folder.
- Keep personal analysis, replay exports, screenshots, model outputs and
  merge scratch files outside the checkout. Use a private sibling folder
  or the user's chosen location. Never commit personal paths or samples.
- When switching from the old layout, preserve any local Live Coach
  manifest, uploads and cache. See README.md for the new data directory.
- For coaching, map suggestions or skill questions, first read the optional
  local file `.local/Privado/PERFIL_OSU.md`. Keep its contents out of Git.

## New chats and the playable client

The user describes a change, tests it with the same launcher, and says
when to share. Handle the Git, build and deployment steps yourself. Keep
one familiar project folder and launcher per collaborator. Explain any
necessary action in plain language. Do not depend on prior chat history.

- First check for the optional local file `neosu_client/active-coach-workspace.txt`
  in the opened project. Its single line names the preferred playable
  workspace. Otherwise use the opened project. Verify a redirected path
  belongs to the same Git repository via `git worktree list` and read
  its instructions. Respect an explicit request to work elsewhere.
- In the playable workspace, inspect `Start_Mirtrax_Osu_Coach_Client.bat`
  and the optional local `neosu_client/launcher-path.txt`. Resolve the
  executable and its working directory before editing. The launcher
  folder may only contain a pointer. Find the actual client checkout
  from the executable path and verify its Git status and source version.
  Keep machine-specific paths local. Never run commands from pointer files.
- Check the active branch, recent commits and differences from GitHub main.
  Preserve local features the user is testing across chats. Continue an
  existing feature on its branch. For independent work use the latest
  shared base and keep unfinished work separate. If the playable build
  includes other pending work, combine changes for local testing separately
  so sharing one task does not silently publish unrelated commits.
- Prefer switching branches in place when safe. Use isolated worktrees
  for concurrent or conflicting edits behind the scenes. Keep the same
  user-facing launcher. Ensure these instructions remain available in
  the playable workspace when changing branches.
- After a client change, build and test the intended source. Deploy the
  verified executable to the launcher's target, preserving maps, settings,
  scores and replays. If locked, use a distinct executable in the same
  game directory and update the local launcher pointer when supported.
  Preserve the last working build on failure. Never close a running game
  without permission. Check the resolved target against the built file
  by hash and use the launcher's `--check` only if implemented.
- Finish by saying what changed, how to test with the usual launcher,
  whether a restart is needed, and whether anything was shared. When
  friends merge work, fetch and compare the actual content before
  replacing a local version. Squashed or manually integrated commits
  can have different IDs. Keep unmerged changes safe.

## Start from the shared version

1. Find the project root with `git rev-parse --show-toplevel`. Check
   `git status -sb`, staged and unstaged changes, untracked files, the
   current branch and `git remote -v`. Check each nested repo you will touch.
2. The shared project is `Mirtraxxx/osu-live-coach` on GitHub. Verify the
   fetch and push destinations before using them. Fetch `origin/main` and
   use it as the starting point for new work. If offline, preserve local
   work, disclose the stale base and retry before publishing.
3. For a new task, create a descriptive branch such as
   `git switch -c your-name/song-select --no-track origin/main`. Continue
   related work on its existing branch. Respect a branch the user names.
   Keep unrelated tasks on separate branches. Leave shared branches alone.
4. Preserve local commits, staged edits and work in progress. If switching
   would disturb them, use an isolated Git worktree from the intended base
   outside this checkout. Give concurrent tasks separate worktrees and
   build directories. If the task depends on unpublished work, base it on
   that work and explain the dependency. Never silently discard, overwrite,
   stash or publish someone else's changes.

## Save and verify locally

- Inspect the diff and run the relevant build and tests. Report any checks
  that failed or could not run. Keep work local while iterating.
- Stage only intended paths or hunks. Review `git diff --cached --stat`,
  `git diff --cached` and `git diff --cached --check`. Commit verified,
  coherent changes locally with a descriptive message. Preserve unrelated
  staged changes. Avoid blanket staging such as `git add -A`.
- Keep credentials, personal data, replays, screenshots, downloaded source
  trees, build output and temporary merge copies out of commits unless
  specifically intended and safe to share. Use a temporary directory for
  scratch files. Never clean up unfamiliar files automatically.

## Package the game client

`neosu_client/` is a separate upstream checkout. Its own origin is not
the coach project. Never push to it as part of this workflow.

For client changes, inspect the project's build workflow and
`neosu_coach_mod/UPSTREAM_BASE.txt`. Save overlay files under
`neosu_coach_mod/src/` and other client source edits in
`neosu_coach_mod/neosu_coach.patch`. Preserve existing changes and keep
overlay files out of the patch. Verify the patch applies to the pinned
base and the patch plus overlay reproduce the intended source. Build that
version. Commit the portable changes in the coach repository. Local client
edits or a working executable alone do not reach collaborators.

## Publish when the user is ready

- A successful build or local commit alone does not authorize a push.
  When the user asks to push, publish or share the work, handle the
  remaining steps automatically within that request. Honor any approval
  already given for the task.
- Fetch again. Review the complete outgoing history and file list against
  the intended base, including earlier commits. If main advanced, integrate
  it into the task branch when appropriate and rerun affected checks.
  Resolve conflicts by comparing both changes. Ask only about genuinely
  ambiguous decisions. Never pick one side wholesale to silence conflicts.
- Push only the intended task branch to the verified coach remote with
  `git push -u origin HEAD:refs/heads/<task-branch>` from that branch.
  Never force-push. Leave GitHub main unchanged unless the user explicitly
  requests integration. Open a pull request only when requested.
- Verify the remote branch hash with `git ls-remote`. Report the link and
  explain in plain language what is saved locally, what is on GitHub, what
  is merged into main and what build is running, when relevant. These are
  separate steps. Never claim a running client was updated without checking.
