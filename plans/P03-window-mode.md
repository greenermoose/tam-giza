# P03: Window mode

- **Status:** not started (waits for PH02 / 0.1.2)
- **Phase:** PH03

## Goal

Add the `--gui` front end on `tam-atom` for `tam-pane`, sharing the
exact `src/core/` model, views, actions, and keybindings as `--tui`.

## Versions

### 0.2.0 Window front end (`--gui`)

- `src/gui/` built on `tam-atom`, linked statically.
- Standard Tamlinux window header and theme integration, matching
  `tam-view` and `tam-edit`.
- All core views (Inbox, Today, Next, Waiting, Projects, Task detail,
  Search/Stale review) using the same actions and keybindings as
  `--tui`.
- Optional mouse support (click to select, scroll, buttons) while
  keeping every action reachable by keyboard.
- Live external-change detection so edits made in `--tui`, CLI, or a
  text editor trigger a clean reload or conflict prompt.

### 0.2.1 Cross-mode parity and craft

- Verify every action and keybinding works identically in `--tui` and
  `--gui`.
- Exercise the shared trial dataset across both modes: edit a task from
  Today in `--tui`, reopen in `--gui`, edit resume notes and state, and
  verify round-trip preservation and restore.
- Polish layout, visual hierarchy, and responsiveness on older
  hardware.

## Acceptance

- `make`, `make test`, and `tam-idol/tools/idol-check` pass.
- Wayland window tests (run outside the sandbox) pass and verify clean
  startup, view switching, and shutdown.
- Editing the trial dataset across `--tui` and `--gui` preserves all
  IDs, links, unknown fields, and notes.
- Fred tries `tam-giza --gui` on `tam-pane` and accepts `0.2.1`.

## Dependencies

- Adds `tam-atom` (linked statically) alongside C17 and `libtam`.

## Risks

- Front-end drift: any logic that decides task readiness, WIP warnings,
  or date filtering belongs in `src/core/`, never duplicated in
  `src/gui/`.

## Open points

- None.
