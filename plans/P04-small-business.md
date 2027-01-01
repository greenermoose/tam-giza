# P04: Small-business features

- **Status:** in progress (0.3.0 done, accepted by Fred
  2027-01-01; 0.3.1 implemented 2027-01-01, awaiting Fred's
  trial; see work/W10-milestones-and-recurrence and
  work/W13-time-ledger-0.3.1)
- **Phase:** PH04

## Goal

Add the small-business layer on top of the proven v1 workspace:
milestones and recurrence, correctable time tracking with bookkeeping
export, scoped client status reports, and standards-based interchange.

## Versions

### 0.3.0 Milestones and recurrence

- `GizaMilestone` records in `milestones/<id>.md` with name, original
  `baseline_date`, current `target_date`, completion `condition`, and
  status.
- Explicit recurrence rules on tasks: fixed calendar cadence (with
  clear missed-occurrence and month-end rules) vs repeat after
  completion.
- Progress summaries that distinguish explicit completions from scope
  growth.

### 0.3.1 Time tracking and bookkeeping handoff

- Start/stop timer and manual interval entry stored in
  `time/<YYYY-MM>.tsv` (`GizaTimeEntry`) with stable entry IDs,
  optional `task_id`, `project_id`, `billable` flag, and `revision`.
- Mundane correction workflow for missed stops, wrong project/task
  assignment, or forgotten blocks of work.
- Repeatable dated CSV and JSON export with a stable column contract
  and export receipts (`exported_at`, `revision`) so corrected or
  re-exported entries reconcile in Tamlinux's bookkeeping software
  without duplicate billing.
- Invoicing, rates, taxes, and payments remain outside `tam-giza` in
  the bookkeeping program.

### 0.3.2 Client reports and interchange

- Previewable, dated client status reports (selected milestones,
  completed work, next work, client decisions needed) exportable as
  plain text or Markdown.
- Strict privacy filtering verified by tests: private tasks/notes,
  internal costs, and other clients are excluded from both preview and
  exported output.
- Interchange:
  - Lossless native workspace backup and restore verification.
  - `todo.txt` line import with preview of parsed priority, project,
    tags, and dates.
  - iCalendar `VTODO` export and import tested with all-day dates,
    timed dates, UTF-8, completion, and unknown properties.
  - Previewed external import showing created, updated, skipped, and
    review-needed records before writing.

## Acceptance

- `make`, `make test`, and `tam-idol/tools/idol-check` pass.
- Automated tests verify:
  - milestone baseline vs forecast tracking and recurrence edge cases;
  - time interval correction, identical-timestamp entries, and
    idempotent re-export reconciliation;
  - client report exclusion of private notes, internal costs, and
    unrelated clients;
  - `todo.txt` and `VTODO` round-trips with preview confirmation.
- Full trial dataset from [arch/requirements.md](../arch/requirements.md)
  passes end-to-end, and Fred accepts `0.3.2`.

## Dependencies

- No new libraries (C17, `libtam`, `tam-atom` only).

## Risks

- Bookkeeping schema drift: keep the CSV/JSON export column contract
  documented and versioned so Tamlinux's bookkeeping program can import
  it reliably.
- Client data leakage: default task visibility to `private` and
  require explicit `visibility: client` opt-in before any task appears
  in a client report.

## Open points

- Exact CSV/JSON column names for the bookkeeping handoff were
  settled at `0.3.1` as export contract version 1 in
  `arch/data-model.md` (no bookkeeping program exists yet to
  coordinate with; the contract is versioned for it).
