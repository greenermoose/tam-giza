# tam-giza roadmap

Project management for a solopreneur or a small business, in text and in
a window.

- **Current version:** 0.0.0 on `dev` (repository only, no code)
- **Progress:** 0 of 1 phases done; PH01 (research and requirements) is
  in progress, waiting for Fred's research report in `ideas/`.
- **Versioning:** 0.0.x is research and documents; each later phase
  takes a minor version range, and each milestone a minor version.

## Phase summary

| Phase | Versions | Goal | Plan | Status |
| --- | --- | --- | --- | --- |
| PH01 | 0.0.x | Research and requirements | [P01-research-and-requirements.md](plans/P01-research-and-requirements.md) | In progress |

## Decided

- 2026-12-30: C17; links only the C library, libtam and tam-atom, all
  static. `--tui` uses libtam-tui and runs in tam-balm or any terminal;
  `--gui` is a tam-atom window on tam-pane, as tam-view and tam-edit do.
- 2026-12-30: The repository starts with the standard set only, at
  0.0.0; code waits for the requirements.

## Phases and milestones

### Phase PH01: Research and requirements (0.0.x) — [P01-research-and-requirements.md](plans/P01-research-and-requirements.md)

| Version | Milestone | Status |
| --- | --- | --- |
| 0.0.0 | Repository to the tam-idol standard | Done (2026-12-30) |
| 0.0.1 | Ideas notes and synthesis from the research report | Planned |
| 0.0.2 | Requirements and the plans for PH02 to PH04 | Planned |

## Later phases (draft)

A draft, not decisions, to revise after the ideas report. Each becomes a
phase in the tables above when P01 writes its plan.

| Phase | Versions | Goal | First milestone |
| --- | --- | --- | --- |
| PH02 | 0.1.x | Core and text mode | 0.1.0: data model, plain-text file format, projects and tasks in `--tui` |
| PH03 | 0.2.x | Window mode | 0.2.0: the same core in a tam-atom window with `--gui` |
| PH04 | 0.3.x | Small-business features | 0.3.0: time, clients, reports and exports, in the order the report suggests |

## How a milestone is done

The acceptance checks in the phase plan pass, Fred tries the build, and
`VERSION`, the phase plan and `ROADMAP.md` are updated in the same change.
