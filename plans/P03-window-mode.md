# P03: Window mode

- **Status:** in progress (0.2.0 done 2027-01-01, accepted by Fred;
  0.2.1 implemented 2027-01-01, awaiting Fred's trial)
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

- **0.2.1 implementation choices (2027-01-01):**
  - Parity matrix over every presenter action: `--tui` and `--gui`
    already shared all decision logic in `src/core/` and
    `src/ui/giza_presenter.{h,c}`; the gaps were test coverage and
    test drivers, not production behaviour. No production parity
    defect was found.
  - `tests/test_gui.c` grows 83 to 195 checks, mirroring the
    `test_tui` scenarios: pause notice, paging/first/last, pane
    toggle, blank capture, blank-clears edit fields, project
    filter set/clear, search submit/cancel, cancel-task confirm,
    modal cancels leaving disk unchanged, reload success/failure,
    conflict keep-edits and copy-failure retry, quit, and a
    320x240 tiny-window render.
  - New test drivers in `src/gui/giza_gui.h` follow the existing
    helper pattern: `giza_gui_app_search` (the find-bar callback
    now shares `apply_search` with it), `giza_gui_app_answer_cancel`
    (the confirm callback now shares `resolve_cancel_task`), and
    `giza_gui_app_cancel_modal` (closes via `atom_dialog_close`).
  - tam-atom allows one active modal per window, and the answer
    helpers bypass the confirm widget's own close, leaving it
    active on that window. Tests therefore give each confirm
    scenario a fresh offscreen window; live use is unaffected
    because the real dialog closes its widget before calling back.
  - `tests/test_parity.c` (115 checks) links both front ends into
    one binary and edits one workspace TUI then GUI then TUI,
    verifying IDs, the blocking link, tags, resume note, body,
    and the unknown field `x_custom_keep` survive both hops.
  - Not covered offscreen: mouse tab/row clicks and the live
    keys-file reload watch (both need real widget/compositor
    events); every action remains reachable by keyboard, as
    required. Craft beyond the tiny-window floor is Fred's trial.

## Open points

- None.
