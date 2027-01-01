# B2 — Failed successor write leaves a completed task without recurrence

- **Status:** Confirmed
- **Severity:** high
- **Affected versions:** 0.3.0 (`b0cf5eb`)
- **Fixed in:**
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

Open. The CLI was used for the fault-injection trial.
