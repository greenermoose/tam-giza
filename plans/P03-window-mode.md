# P03: Window mode

- **Status:** in progress (0.2.0 done 2027-01-01, accepted by Fred;
  next 0.2.1 cross-mode parity and craft)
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

- **0.2.0 implementation choices (2027-01-01):**
  - Shared presenter/action layer in `src/ui/giza_presenter.{h,c}`
    keeps tabs, key actions, `--binds`, row columns/roles, detail
    lines, WIP warnings, and clarify/edit validation identical between
    `--tui` and `--gui`.
  - List and detail toggle in place (`Enter`/`Tab` opens detail,
    `Escape`/`Shift+Tab` returns), matching `--tui`.
  - Body editing (`Shift+B`) opens an in-window `atom_text_view_add`
    modal with Save/Cancel and conflict protection (no `$EDITOR`
    suspend in `--gui`).
  - Live external-change detection uses `tam_watch` directory watches
    with a 200 ms one-shot debounce (zero wakeups while idle; 500 ms
    fallback timer only when `tam_watch_add_dir` fails).
  - Offscreen tests (`tests/test_gui.c`, 83 checks) and headless
    compositor check (`tests/headless.sh`, 0 idle wakeups) pass under
    `make test` and `make sanitize`.

## Open points

- None.
