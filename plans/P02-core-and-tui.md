# P02: Core and text mode

- **Status:** in progress (0.1.0 done 2026-12-30, 0.1.1 done 2026-12-31;\n  0.1.2 implemented 2026-12-31, awaiting Fred's trial; see P06)
- **Phase:** PH02

## Goal

Build the C17 core (`src/core/`), plain-text storage, CLI subcommands,
and the `--tui` interface on `libtam-tui`, covering the full version 1
daily workflow from [arch/requirements.md](../arch/requirements.md).

## Versions

### 0.1.0 Core, storage, and recovery

- Repository code scaffold to the Tamlinux Make standard: `Makefile`
  (with `TIMING`, `build/tam-giza`, `make test`, `make install`,
  `make uninstall`, `make clean`), `src/core/`, `tests/`, `playpen/`.
- C17 data model (`GizaWorkspace`, `GizaProject`, `GizaTask` with
  reserved PH04 fields) from [arch/data-model.md](../arch/data-model.md).
- Plain-text parser and canonical writer from
  [arch/file-format.md](../arch/file-format.md), preserving unknown
  header fields and Markdown body text byte-for-byte.
- Atomic writes (temp file + `fsync` + `rename` + dir `fsync`), stray
  temp-file detection, external-edit conflict detection, and `blocked_by`
  cycle checking.
- Unit tests in C (`tests/test_core.c`) covering round-trips, unknown
  fields, interrupted saves, conflict detection, and clean workspace
  restore.

### 0.1.1 Query engine and CLI

- Pure query engine over `GizaWorkspace`: Inbox, Today, Next, Waiting
  (showing explicit date, `waiting_on`, or blocking predecessor
  reasons), Project list, Search, aging/stale list, and advisory WIP
  count.
- Non-interactive CLI subcommands (`tam-giza init`, `add`, `list`,
  `show`, `edit`, `done`, `check [--clean-tmp]`) with stable exit
  codes and predictable output for scripting and local agents.
- CLI integration tests in Lua 5.5 (`tests/test_cli.lua`) exercising
  capture, clarify/refile, date filters across midnight, blocking
  resolution, and workspace validation.

### 0.1.2 Text mode (`--tui`)

- `src/tui/` built on `libtam-tui` running in `tam-balm`, console, and
  terminals, usable on small terminal sizes.
- Views: Inbox, Today, Next, Waiting, Projects, Task detail/notes, and
  Search/Stale review.
- Full keybindings documented in [keys/keybindings.md](../keys/keybindings.md)
  following the Tamlinux keybinding standard and passing
  `tam-idol/tools/check-keys.lua`.
- Interactive capture (title-only), clarify/refile, state transitions,
  resume note editing, advisory WIP warning, and conflict prompt.
- End-to-end trial on the shared trial dataset from
  [arch/requirements.md](../arch/requirements.md).

## Acceptance

- `make`, `make test`, and `tam-idol/tools/idol-check` pass cleanly on
  glibc and musl with zero warnings.
- `tam-idol/tools/check-keys.lua` passes on `keys/keybindings.md`.
- Core tests pass under AddressSanitizer / UndefinedBehaviorSanitizer.
- Interrupted save, conflict detection, and clean workspace restore
  tests pass.
- Fred tries `tam-giza --tui` on the trial dataset and accepts `0.1.2`.

## Dependencies

- C17 standard library.
- `libtam` (including `libtam-tui`), linked statically.
- Lua 5.5 for CLI test scripts only.

## Risks

- Small-terminal layout crowding: keep the primary list and task detail
  usable at 80x24 without requiring a wide screen.
- Editing Markdown bodies inside `--tui`: start with a simple inline
  editor or `$EDITOR` handoff (atomic reload + conflict check) rather
  than building a second full text editor.

## Open points

None.
