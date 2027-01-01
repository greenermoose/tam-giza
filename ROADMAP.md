# tam-giza roadmap

Project management for a solopreneur or a small business, in text and in
a window.

- **Current version:** 0.3.1 on `dev` (PH03 accepted 2027-01-01;
  PH04 0.3.0 accepted by Fred 2027-01-01; 0.3.1 implemented
  2027-01-01, awaiting Fred's trial)
- **Progress:** 3 of 4 phases done (PH01, PH02, PH03); PH04
  (small-business features) is in progress with 0.3.0 done and
  0.3.1 implemented and awaiting Fred's trial.
- **Versioning:** 0.0.x is research and documents; each later phase
  takes a minor version range, and each milestone a minor version.

## Phase summary

| Phase | Versions | Goal | Plan | Status |
| --- | --- | --- | --- | --- |
| PH01 | 0.0.x | Research and requirements | [P01-research-and-requirements.md](plans/P01-research-and-requirements.md) | Done |
| PH02 | 0.1.x | Core and text mode (`--tui`) | [P02-core-and-tui.md](plans/P02-core-and-tui.md) | Done |
| PH03 | 0.2.x | Window mode (`--gui`) | [P03-window-mode.md](plans/P03-window-mode.md) | Done |
| PH04 | 0.3.x | Small-business features | [P04-small-business.md](plans/P04-small-business.md) | In progress |

## Decided

- 2026-12-30: C17; links only the C library, libtam and tam-atom, all
  static. `--tui` uses libtam-tui and runs in tam-balm or any terminal;
  `--gui` is a tam-atom window on tam-pane, as tam-view and tam-edit do.
- 2026-12-30: The repository starts with the standard set only, at
  0.0.0; code waits for the requirements.
- 2026-12-30: Version 1 (`PH02` + `PH03`) covers the core personal and
  small-job loop: inbox capture, projects, tasks with stable IDs,
  Today/Next/Waiting views, distinct due/scheduled/wait-until dates,
  blocking links, resume notes, and an advisory WIP warning.
- 2026-12-30: Time tracking (correctable intervals with dated CSV/JSON
  export) lives in `PH04`; invoicing, rates, taxes and payments belong
  in Tamlinux's planned bookkeeping software.
- 2026-12-30: Version 1 uses single-user local plain-text files
  (Git-friendly one-record-per-file layout, atomic saves, visible
  conflict detection), reserving `assignee` and `client` fields for
  `PH04` read-only client reports; no server or multi-user permissions
  in version 1.

## Phases and milestones

### Phase PH01: Research and requirements (0.0.x) — [P01-research-and-requirements.md](plans/P01-research-and-requirements.md)

| Version | Milestone | Status |
| --- | --- | --- |
| 0.0.0 | Repository to the tam-idol standard | Done (2026-12-30) |
| 0.0.1 | Ideas notes and synthesis from the research report | Done (2026-12-30) |
| 0.0.2 | Requirements, data model, file format and plans for PH02 to PH04 | Done (2026-12-30) |

### Phase PH02: Core and text mode (0.1.x) — [P02-core-and-tui.md](plans/P02-core-and-tui.md)

| Version | Milestone | Status |
| --- | --- | --- |
| 0.1.0 | Core data model, plain-text storage, atomic save and recovery tests | Done (2026-12-30) |
| 0.1.1 | Query engine (Inbox, Today, Next, Waiting, Search) and CLI | Done (2026-12-31) |
| 0.1.2 | `--tui` on libtam-tui, keybindings and trial dataset | Done (2027-01-01, accepted via 0.1.3) |
| 0.1.3 | Edit safety fixes on conflict copies and editor failures | Done (2027-01-01, accepted by Fred) |

### Phase PH03: Window mode (0.2.x) — [P03-window-mode.md](plans/P03-window-mode.md)

| Version | Milestone | Status |
| --- | --- | --- |
| 0.2.0 | `--gui` on tam-atom with shared core, keys and live reload | Done (2027-01-01, accepted by Fred) |
| 0.2.1 | Cross-mode parity (`--tui` and `--gui`) and craft | Done (2027-01-01, accepted by Fred) |

### Phase PH04: Small-business features (0.3.x) — [P04-small-business.md](plans/P04-small-business.md)

| Version | Milestone | Status |
| --- | --- | --- |
| 0.3.0 | Milestones (baseline vs forecast) and explicit recurrence | Done (2027-01-01, accepted by Fred) |
| 0.3.1 | Correctable time ledger and bookkeeping CSV/JSON export | Implemented 2027-01-01, awaiting Fred's trial |
| 0.3.2 | Scoped client status reports and `todo.txt` / `VTODO` interchange | Planned |

## How a milestone is done

The acceptance checks in the phase plan pass, Fred tries the build, and
`VERSION`, the phase plan and `ROADMAP.md` are updated in the same change.
