# B2 — Failed successor write leaves a completed task without recurrence

- **Status:** Fix available
- **Severity:** high
- **Affected versions:** 0.3.0 (`b0cf5eb`)
- **Fixed in:** `71615f5` (dev)
- **Reported:** 2027-01-01, 0.3.0 trial

## What happens

If saving the successor fails, CLI completion reports an I/O error.
The original task is already saved as done. Repeating the command
after storage recovers leaves the successor missing, and `check` reports
`Workspace OK`.

## What should happen

After storage recovers, retrying completion should leave exactly one
successor on disk.

## Steps to reproduce

In a fresh workspace, add a January 31 task with `fixed 1mo`.
While running `tam-giza --today 2027-01-31 done t-20270131-0001`,
inject `EIO` into the final `rename` for the successor path
`tasks/t-20270131-0002.md` only. Allow the rename for the original task.

The command exits 1 with `tam-giza: save successor task: I/O error`.
Show the original task and verify `state: done (closed)`. Retry the same
command with normal writes and verify that the successor is still absent.

## Cause

Completion saves the original before it writes the successor. Its retry
sees an already completed task and skips successor creation.

## Fix and verification

Fixed in `71615f5`. Successors carry `repeat_of: <source id>` and
completion is idempotent: it reuses a linked successor already in
the workspace, spawns a missing one when an already-done recurring
task is retried (dated from the retry date; `fixed` stays on the
anchor cadence, `after-done` counts from the retry), and recognizes
legacy 0.3.0 successors without the link by title, rule, milestone,
and computed dates. Every front end (CLI done/edit, TUI done/edit,
GUI done/edit) now saves the successor before the original and
reports a failed successor save instead of success, so the
original stays open on disk when the successor save fails. The
CLI was used for the fault-injection trial.

Verified 2027-01-01 at `71615f5` with state-based reproducers of
the exact on-disk failure states (the LD_PRELOAD EIO shim from the
trial was not rerun): `test_cli` B2 deletes the successor file
after a done and confirms the retry recreates exactly one
successor and a further retry adds none, and confirms a
crash-between-saves workspace (open parent beside its saved
successor) completes without duplicating; `test_query` covers
heal, reuse, and legacy recognition at the core level.
`make test` and `make sanitize` pass. Note `check` still reports
OK on a lost-successor workspace until a retry heals it, and
deleting a successor then retrying `done` recreates it.
