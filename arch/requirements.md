# tam-giza requirements

This document defines who uses `tam-giza`, what version 1 (`PH02` +
`PH03`) must and must not do, and how small-business features (`PH04`)
extend the core without breaking earlier files.

It builds on [arch/principles.md](principles.md),
[ideas/synthesis.md](../ideas/synthesis.md), and Fred's 2026-12-30
decisions in [P01](../plans/P01-research-and-requirements.md).

## Who uses tam-giza

- A solopreneur or small business (1 to 10 people) managing client jobs,
  internal projects, and personal errands from local plain-text files.
- Version 1 is single-user on local files. Assignee and client fields
  are reserved in the schema so later small-business features attach
  cleanly without migrating every task.

## Core daily workflow

1. **Capture** work quickly into the inbox with only a title.
2. **Clarify** inbox items into verb-first next actions: assign an
   owning project, optional tags, dates, dependencies, or defer/drop.
3. **Choose** today's work from cross-project **Today** and **Next**
   views with project context visible and an advisory WIP warning.
4. **Pause and resume** cleanly using a short one-line resume note and
   a freeform Markdown body on the task.
5. **See what is blocked or stale** in **Waiting** (with the specific
   date, person, or predecessor holding it up) and aging/re-entry views
   after a busy week.

## Version 1 must have (`PH02` TUI + `PH03` GUI)

### Projects and tasks

- **One record across every view.** Projects and tasks live once in the
  core; Inbox, Today, Next, Waiting, Project, and Search are queries
  over the same records.
- **Persistent IDs.** Every task has a stable ID independent of its
  title, file move, or display row number. Display rows use short UI
  numbers; links and exports always reference persistent IDs.
- **Single owning project + free tags.** Every clarified task belongs
  to at most one project (inbox tasks may have none). Tags cut across
  projects without duplicating tasks.
- **Explicit states.** `inbox`, `next`, `doing`, `waiting`, `someday`,
  `done`, and `cancelled`.
- **Distinct dates.** `scheduled` (intended start), `due` (promised
  deadline), and `wait_until` (deferred until date).
- **Blocking links and reasons.** Optional `blocked_by` task IDs (cycle-
  checked) and `waiting_on` text so Waiting explains *why* a task is
  unavailable.
- **Resume note and body.** A short one-line `resume_note` shown in
  summaries plus a freeform Markdown note body preserved intact across
  structured edits.
- **Advisory WIP warning.** Configurable soft limit on `doing` tasks
  (workspace default, optional per-project override). Exceeding it
  shows a visible warning and never locks the user out.
- **Aging and re-entry.** Show how long open tasks have sat untouched
  so stale items can be rescheduled, deferred, or dropped in review.
- **Reserved PH04 fields.** Carry optional `client`, `assignee`,
  `milestone`, `visibility` (`private` or `client`), and `billable`
  fields in the schema from `0.1.0`.

### Interfaces

- **One core, two interactive modes, plus CLI.**
  - `tam-giza --tui`: `libtam-tui` interface for `tam-balm`, console,
    and terminals. Useful on small terminal screens.
  - `tam-giza --gui`: `tam-atom` window on `tam-pane` with the standard
    Tamlinux window header and identical actions and keys. Mouse helps
    but is never required.
  - Non-interactive CLI subcommands (`add`, `list`, `show`, `done`,
    `check`) for scripting and local automation.
- **Keyboard first.** Same keys in `--tui` and `--gui`, following the
  Tamlinux keybinding standard (`keys/keybindings.md`).

### Data and recovery

- **Plain-text local files.** Human-readable without `tam-giza`,
  Git-friendly (one record per file), no server, no account, no daemon.
- **Atomic writes.** Interrupted saves leave either the previous valid
  file or the complete new file, never a half-written record.
- **Unknown-field preservation.** Unrecognized header fields and body
  whitespace survive round-trip edits intact.
- **Visible conflict detection.** If a file changes on disk while open,
  refuse silent overwrite and surface the conflict clearly.
- **Clean restore.** Copying the workspace directory to a fresh
  location restores all tasks, projects, IDs, notes, and links without
  needing Git or a rebuild step (any cache index is disposable).

## Version 1 must not have

- No server, network daemon, user accounts, or live multi-user
  permissions.
- No invoicing, tax calculation, billing rates, or payment ledger.
  Invoicing and accounting belong in Tamlinux's planned bookkeeping
  software.
- No built-in chat, whiteboards, OKR/strategy hierarchies, story
  points, or velocity charts.
- No default composite urgency score hiding why tasks are ordered.
- No mandatory Git knowledge for ordinary backup or conflict recovery.
- No external libraries beyond the C17 standard library, `libtam`
  (with `libtam-tui`), and `tam-atom`, all linked statically.

## Small-business layer (`PH04`, `0.3.x`)

Built on the same plain-text workspace after `--tui` and `--gui` are
usable:

- **Milestones and recurrence (`0.3.0`).** Named milestones with target
  date, preserved original baseline date, and completion condition;
  explicit recurrence (fixed calendar cadence vs repeat after
  completion).
- **Time tracking and bookkeeping handoff (`0.3.1`).** Start/stop and
  correctable time intervals with stable entry IDs and `billable` flag,
  plus a repeatable dated CSV/JSON export with export receipts so
  corrected or re-exported entries reconcile without duplicate billing.
- **Client status reports and interchange (`0.3.2`).** Previewable,
  dated client reports (completed work, next work, milestones, client
  decisions needed) that strictly exclude private notes, internal costs,
  and unrelated clients; `todo.txt` line import, iCalendar `VTODO`
  export/import, and previewed external imports.

## Trial dataset for acceptance

Every major milestone (`0.1.2`, `0.2.1`, `0.3.2`) is verified against
one shared trial dataset:

- One multi-day client job with a pending client decision, a refiled
  task, a blocked task, and a weekly recurring task (in `PH04`).
- One unrelated personal errand and one task for a second client.
- In `PH02` and `PH03`: capture to inbox, clarify, edit from Today in
  `--tui`, reopen in `--gui`, interrupt a save, and restore from a
  fresh copy of the workspace files.
- In `PH04`: record two time intervals, correct a missed stop, export
  and re-export time to verify deduplication, and preview a client
  report confirming private notes, internal costs, and the second
  client are excluded.
