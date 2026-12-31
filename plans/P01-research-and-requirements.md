# P01: Research and requirements

- **Status:** in progress, 0.0.0 (repository created; waiting for the
  research report)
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

## Versions

### 0.0.0 Repository (done 2026-12-30)

- The tam-idol 1.17.1 standard set, README, ROADMAP.md, this plan,
  `arch/principles.md` and a `keys/keybindings.md` stub.

### 0.0.1 Ideas

- Fred adds his research report to `ideas/`.
- One `ideas/<project>.md` per program the report covers, in the
  `ideas/README-ideas` format, with a verdict on each idea.
- `ideas/synthesis.md` gathers the best ideas by topic.
- List any reference clones in `ideas/sources`.

### 0.0.2 Requirements

- `arch/requirements.md`: who uses tam-giza, what they do with it, and
  what version 1 must and must not do.
- `arch/data-model.md` and `arch/file-format.md` drafts.
- Plans for PH02 to PH04, and a revised ROADMAP.md.

## Acceptance

- `tools/idol-check` (from tam-idol) passes.
- Every idea in the report has a verdict, and every adopted idea has a
  place in a plan.
- Fred approves the requirements and the PH02 plan.

## Dependencies

None added. The program's dependencies are set out in
`arch/principles.md`.

## Risks

- Scope creep: project management programs grow into everything.
  Version 1 is small on purpose; anything else goes to a later phase.
- Overlap with Tamlinux's planned bookkeeping software: billing and
  invoices may belong there. Settle where the line is in 0.0.2.

## Open points

- Which features version 1 must have (waits for the report).
- Whether time tracking and invoicing belong in tam-giza or in the
  bookkeeping program.
- Whether several people share one project file, and how (Git, a shared
  folder, or not at all in version 1).
