# tam-giza file format

`tam-giza` stores a workspace as plain-text UTF-8 files in one
directory. Every file is readable and editable in an ordinary text
editor, diffs cleanly in Git, and needs no external parser library in
C17.

## Workspace layout

```text
<workspace>/
  giza.conf                  # workspace settings and format version
  projects/<slug>.md         # one file per project
  tasks/<id>.md              # one file per active task
  archive/<YYYY>/<id>.md     # optional archived done/cancelled tasks
  milestones/<id>.md         # one file per milestone (since 0.3.0)
  time/<YYYY-MM>.tsv         # PH04: monthly time-entry ledger
  .giza-index                # optional rebuildable cache (disposable)
```

One file per task ensures that edits to unrelated tasks touch separate
files and merge cleanly. `.giza-index`, if created, is never
authoritative and can be deleted at any time without data loss.

## Record syntax (`projects/*.md`, `tasks/*.md`, `milestones/*.md`)

Each record file has two parts separated by a single line containing
`---`:

1. **Header:** one `key: value` pair per line, UTF-8, LF line endings.
   - Keys are ASCII lowercase letters, digits, and underscores
     (`[a-z][a-z0-9_]*`).
   - Whitespace immediately after `:` is stripped on read; canonical
     output writes `key: value`.
   - Empty lines and `#` comment lines are not written by `tam-giza`,
     and unknown `key: value` lines are preserved verbatim in their
     original relative order on save.
   - Multi-value fields (`tags`, `blocked_by`) use comma-separated
     values (`tags: client-a, backend`).
   - Dates use `YYYY-MM-DD`; timestamps use UTC `YYYY-MM-DDTHH:MM:SSZ`.
   - Booleans use `true` or `false`.
2. **Separator:** a line containing exactly `---`.
3. **Body:** optional freeform Markdown text, preserved byte-for-byte
   (trailing newline normalized only if missing at EOF).

### Example task file (`tasks/t-20261230-0001.md`)

```text
format: 1
id: t-20261230-0001
title: Send revised quote to Harbor Roasters
state: waiting
project: p-20261230-001
priority: high
scheduled: 2026-12-30
due: 2027-01-05
wait_until: 2027-01-02
waiting_on: Sam to confirm delivery dates
blocked_by: t-20261230-0002
tags: quote, client
resume_note: Draft is in quotes/harbor-v2.md; update section 3 once dates arrive
visibility: client
billable: true
created_at: 2026-12-30T14:10:00Z
updated_at: 2026-12-30T15:42:00Z
---
Spoke with Sam on Tuesday. They want two delivery options:
- standard 3-week schedule
- expedited 10-day schedule
```

### Example milestone file (`milestones/m-20270131-001.md`, since `0.3.0`)

```text
format: 1
id: m-20270131-001
project: p-20261230-001
name: Quote sent
baseline_date: 2027-01-31
target_date: 2027-02-14
condition: Client confirms the revised quote in writing
status: open
---
```

Task files may carry `milestone: <id>` and a `repeat:` rule
(`fixed 1mo`, `after-done 7d`), with `repeat_anchor:` and
`repeat_of:` bookkeeping headers on recurring tasks and their
successors; see `arch/data-model.md`, "Recurrence". Milestone files use the same header syntax, with
`project:` naming the owning project. `visibility: client` is
written only when non-default, exactly as on tasks.

### Workspace config (`giza.conf`)

Uses the same `key: value` lines without a `---` body:

```text
format: 1
default_wip_limit: 3
stale_days: 14
```

### Time ledger (`time/<YYYY-MM>.tsv`, `PH04`)

Tab-separated UTF-8 lines with a fixed header row so entries stay
compact, diffable, and easy to inspect:

```text
id	task_id	project_id	start	end	billable	revision	exported_at	note
e-20261230-0001	t-20261230-0001	p-20261230-001	2026-12-30T14:15:00Z	2026-12-30T15:00:00Z	true	1		Drafted quote options
```

Tabs or newlines inside `note` are escaped on write (`\t`, `\n`, and
`\\` for a literal backslash) and unescaped on read; any other escape
is a parse error. Each line after the header has exactly nine
tab-separated fields in header order; `billable` is `true` or
`false`, `revision` is a positive integer, and a non-empty `end`
must not precede `start`. The entry's month is its `start` month:
saving rewrites the whole month file atomically (other months are
untouched), and an external edit to the month file since load is a
conflict, as for task files. Builds older than 0.3.1 do not scan
`time/` and leave it untouched.

## Atomic writes and crash safety

Every write to a workspace file follows this sequence:

1. Create `<target>.tmp.<pid>` in the same directory as `<target>`.
2. Write the complete formatted file and check for short writes/errors.
3. Call `fsync()` on the temporary file descriptor and close it.
4. Call `rename()` to replace `<target>` atomically.
5. Call `fsync()` on the parent directory.

If a crash or power loss interrupts the write, `<target>` still holds
either the previous complete record or the new complete record. On
startup, any stray `*.tmp.*` files are reported (never silently
applied) and can be inspected or cleaned with `tam-giza check`.

## Conflict detection

When `tam-giza` loads a file, it records a 64-bit content hash
(`disk_hash`) and `mtime`. Before overwriting a file on save:

1. Re-read the current file on disk (if it still exists) and compute
   its hash.
2. If the hash differs from `disk_hash`, **do not overwrite**.
3. Mark the record as conflicted, surface both the on-disk change and
   the in-memory edit to the user (or exit non-zero in CLI mode), and
   let the user choose to reload, keep local, or save a copy.

This catches concurrent edits from a text editor, another `tam-giza`
window, or a Git pull without requiring Git for recovery.

## Schema versioning and migration

- Every file starts with `format: 1`.
- A newer version of `tam-giza` opens `format: 1` files cleanly and
  never upgrades a workspace silently; migrations are explicit,
  tested, and reversible.
- An older version of `tam-giza` encountering a higher `format:` number
  refuses to write that file and prints a clear upgrade message.
