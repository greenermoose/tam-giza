# P06: Text mode (--tui) (0.1.2)

- **Status:** done (implemented 2026-12-31; accepted by Fred via
  0.1.3 on 2027-01-01)
- **Phase:** PH02 (supporting plan for [P02-core-and-tui.md](P02-core-and-tui.md), milestone `0.1.2`)

## Goal

Implement milestone **0.1.2** of `tam-giza` (`plans/P02-core-and-tui.md`):

1. **`src/tui/giza_tui.{h,c}` on `libtam-tui`**: tabs for
   Inbox, Today, Next, Waiting, Projects, Stale, Search; task
   detail/notes view; usable at 80x24 in `tam-balm`, console, and
   terminals. All views are queries over the existing pure engine
   (`src/core/giza_query.{h,c}`); no new core logic.
2. **Interactive actions** through the `tam_tui_actions` table
   (context `tam-giza`): capture (title only), clarify/refile,
   state transitions, resume-note editing, advisory WIP warning,
   conflict prompt. Markdown body editing starts as a `$EDITOR`
   handoff (suspend, edit temp file, resume, atomic reload +
   conflict check), per P02's risk note.
3. **Keys**: full table in `keys/keybindings.md` generated to match
   `tam-giza --binds`, passing `tam-idol/tools/check-keys.lua`.
4. **Tests**: headless C tests (`tests/test_tui.c`) driving the TUI
   in memory (`tty == NULL`, fed keys, cell assertions), run under
   `make test` and `make sanitize` like the other suites.
5. **Trial dataset**: expand `playpen/sample-workspace` to the
   shared trial dataset in `arch/requirements.md` (minus the PH04
   recurring task): multi-day client job with pending decision,
   refiled task, blocked task, second client, personal errand,
   stale task.
6. **Milestone records**: bump `VERSION` to `0.1.2`, update
   `ROADMAP.md`, `plans/P02-core-and-tui.md`, `README`,
   `work/WHATNOW`, add `work/W6-tui`, and record provenance in the
   private blame ledger without pushing `tamlinux-private`.

## Decisions (2026-12-31)

Fred said "Go" to the plan for this slice, which authorizes building
0.1.2 while the 0.1.1 CLI trial is still outstanding; Fred tries the
1.1/0.1.2 build together at acceptance. 0.1.2 is marked Done only
when Fred tries `--tui` on the trial dataset and accepts it (P02
acceptance); until then it reads "implemented, awaiting Fred's
trial".

Architecture:

- Dispatch inside `giza_cli_main` after `split_globals`, so
  `-w/--workspace` and `--today` resolution is shared with the CLI;
  `--tui` calls `giza_tui_main`, `--binds` prints the action table
  (the `tam-view`/`tam-edit` pattern). `src/main.c` is unchanged.
- Linkage mirrors `tam-edit`: a `libtam-tui` pkg-config probe
  (`LIBTAM_TUI_MIN`) beside the existing `libtam` probe, with its
  archives added to the link and relink dependencies.
- Real-terminal loop follows the tty-backed `tam_tui_open` form
  (`tam_tui_options.tty`), with `tam_tty_read` + resize watch +
  keys-watch fd, `tam_tui_feed`/`tam_tui_next` events, and the
  50 ms escape timeout via `tam_tui_waiting`/`tam_tui_timeout`.
- Selection is held by persistent task ID and restored after every
  reload, so external edits never move the cursor to another task.
- No live file watcher in 0.1.2 (that is PH03 `--gui`): reload
  before each save; conflicts offer reload / save conflict copy /
  cancel. Read-only newer-format tasks refuse edits.
- Clarify/edit runs as a prompt sequence (state, project, priority,
  scheduled, due, wait_until, waiting_on, resume note, tags) seeded
  with current values; Enter keeps, blank clears optional fields,
  Escape abandons the whole edit with nothing applied.
- Quick actions: `Ctrl+N` new, `Enter` detail, `e` edit/clarify,
  `d` done, `x` cancel task (confirmed), `r` resume note,
  `B` body via `$EDITOR`, `R` reload, `Ctrl+F` search; view
  switching uses the standard list keys (`Alt+1`..`Alt+7`,
  `Alt+n`/`Alt+p`, tabs strip). The shared app keys (guide, quit,
  commands, cancel, pause) are declared with the standard action
  ids (`guidance`, `execute`, ...) as `tam-view` does, so user key
  files and `--binds` agree with the standard Ctrl map; the list
  keys come from `tam_tui_actions_add_list`.

## Dependencies

- No new external dependencies: C17, static `libtam` and
  `libtam-tui` (which pulls `libtam-actions`/`libtam-keymap`).
  Lua 5.5 only for the existing CLI tests and repo checkers.

## Risks

- **Real-terminal behaviour is not proven by in-memory tests**;
  Fred's trial in `tam-balm`/a terminal is the acceptance gate.
- **Key collisions** with the shared app/list tables: mitigated by
  using the actions framework and checking `--binds` output, not
  just the Markdown table.
- **Small terminals**: library draws a too-small notice below
  20x5; layout is exercised at 80x24 and tiny sizes headlessly.
- **Musl build** (named in P02 acceptance) is only claimed if a
  musl toolchain is available on the build host.

## Acceptance / Verification Plan

Run inside `/home/fred/Code/tamlinux/tam-giza`:

```bash
make clean && make
make test
make sanitize
lua5.5 /home/fred/Code/tamlinux/tam-idol/tools/check-lua55.lua .
/home/fred/Code/tamlinux/tam-idol/tools/idol-check .
lua5.5 /home/fred/Code/tamlinux/tam-idol/tools/check-keys.lua .
```

Manual smoke on a temp copy of `playpen/sample-workspace` (never
the tracked files): capture, clarify from Inbox, edit from Today,
complete a blocker and see the dependent unblock, external edit
then save shows the conflict prompt, restore from a fresh copy.
Then Fred tries `tam-giza --tui` on the trial dataset.
