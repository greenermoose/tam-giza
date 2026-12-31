# P01: Research and requirements

- **Status:** in progress, 0.0.2 (0.0.1 done; 0.0.2 requirements and
  plans drafted, awaiting Fred's approval)
- **Phase:** PH01

## Goal

Learn what solopreneurs and small businesses need from a project
management program, and what existing programs do well and badly, then
write the requirements and the plans that turn them into tam-giza.

## Decisions

- 2026-12-30, Fred: tam-giza is a project management program for a
  solopreneur or a small business. It is written in C and depends on
  nothing but the C library and libtam, with tam-atom for the window. It
  works as text (`--tui`, in tam-balm or a terminal) and as a window
  (`--gui`, on tam-pane).
- 2026-12-30, Fred: this repository starts with the tam-idol standard
  set only, at 0.0.0, and is published on GitHub on `dev`.
- 2026-12-30, Fred: version 1 (`PH02` + `PH03`) targets the core
  personal/small-job loop: inbox capture, projects, tasks with stable
  IDs, Today/Next/Waiting views, distinct due/scheduled/wait-until
  dates, blocking links, resume notes, and an advisory WIP warning.
- 2026-12-30, Fred: `tam-giza` tracks correctable time intervals in
  `PH04` and exports dated CSV/JSON to Tamlinux's planned bookkeeping
  software; invoicing, rates, taxes and payments stay in bookkeeping.
- 2026-12-30, Fred: version 1 uses single-user local plain-text files
  (Git-friendly layout, atomic saves, visible conflict handling),
  reserving `assignee` and `client` fields for `PH04` read-only client
  reports; no server or multi-user permissions in version 1.

## Versions

### 0.0.0 Repository (done 2026-12-30)

- The tam-idol 1.17.1 standard set, README, ROADMAP.md, this plan,
  `arch/principles.md` and a `keys/keybindings.md` stub.

### 0.0.1 Ideas (done 2026-12-30)

- Fred added `ideas/open-source-project-management-programs-2026-12-30.md`
  and its 52-row companion CSV.
- 60 `ideas/<project>.md` notes cover every catalog entry plus local-
  file comparisons in the `ideas/README-ideas` format, with verdicts
  linking adopted ideas to `P02`, `P03`, or `P04`.
- `ideas/synthesis.md` gathers the best ideas by topic and defines the
  shared trial dataset.
- `ideas/sources` checked (no reference clones needed yet).

### 0.0.2 Requirements (drafted 2026-12-30; awaiting Fred's approval)

- [arch/requirements.md](../arch/requirements.md): users, v1 must-have
  and must-not-have scope, `PH04` boundaries, and trial dataset.
- [arch/data-model.md](../arch/data-model.md) and
  [arch/file-format.md](../arch/file-format.md).
- Phase plans [P02](P02-core-and-tui.md), [P03](P03-window-mode.md)
  and [P04](P04-small-business.md), and revised [ROADMAP.md](../ROADMAP.md).

## Acceptance

- `tools/idol-check` (from tam-idol) passes. (Passed 2026-12-30.)
- Every idea in the report has a verdict, and every adopted idea has a
  place in a plan. (Done 2026-12-30.)
- Fred approves the requirements and the PH02 plan. (Waiting for Fred.)

## Dependencies

None added. The program's dependencies are set out in
`arch/principles.md`.

## Risks

- Scope creep: project management programs grow into everything.
  Version 1 is small on purpose; anything else goes to a later phase.
- Overlap with Tamlinux's planned bookkeeping software: settled on
  2026-12-30 — time intervals and dated CSV/JSON export live in `PH04`;
  invoicing, rates, taxes and payments live in bookkeeping.

## Open points

None. All three initial open points were decided by Fred on 2026-12-30.
PH01 closes once Fred approves `arch/requirements.md` and `P02`.
