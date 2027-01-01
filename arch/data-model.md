# tam-giza data model

This document specifies the in-memory structures, states, and invariants
owned by `src/core/`. The core depends only on the C17 standard library
and `libtam`; it draws nothing and knows nothing about `libtam-tui` or
`tam-atom`.

## Core entities

### `GizaWorkspace`

Holds the open workspace directory and all loaded records:

- `root_path`: path to the workspace directory.
- `format_version`: integer schema version (starts at `1`).
- `default_wip_limit`: advisory soft limit for `doing` tasks (default `3`,
  `0` disables warning).
- `projects`: array of `GizaProject`.
- `tasks`: array of `GizaTask`.
- `milestones`: array of `GizaMilestone` (since `0.3.0`).
- `time_entries`: array of `GizaTimeEntry`, loaded from the
  `time/<YYYY-MM>.tsv` ledgers (`0.3.1`).
- `dirty` / `conflicts`: tracking for unsaved edits and external disk
  changes.

### `GizaProject`

| Field | Type | Required | Notes |
| --- | --- | --- | --- |
| `id` | string | yes | Stable identifier (e.g. `p-20261230-001` or slug-independent ID) |
| `slug` | string | yes | Filename stem (`[a-z0-9-]+`), unique within workspace |
| `name` | string | yes | Human-readable display title |
| `status` | enum | yes | `active`, `paused`, `done`, `archived` |
| `client` | string | no | Reserved for `PH04` client scoping and reporting |
| `wip_limit` | int | no | Optional per-project override (`-1` = use workspace default) |
| `created_at` | timestamp | yes | UTC ISO-8601 (`YYYY-MM-DDTHH:MM:SSZ`) |
| `updated_at` | timestamp | yes | UTC ISO-8601 |
| `unknown_fields` | kv list | no | Preserved verbatim on save |
| `notes` | string | no | Freeform Markdown body |

### `GizaTask`

| Field | Type | Required | Notes |
| --- | --- | --- | --- |
| `id` | string | yes | Persistent unique ID (e.g. `t-20261230-0001`), never reused |
| `title` | string | yes | Single-line summary; the only field required for inbox capture |
| `state` | enum | yes | `inbox`, `next`, `doing`, `waiting`, `someday`, `done`, `cancelled` |
| `project_id` | string | no | Owning project `id` (at most one; empty allowed for inbox/errands) |
| `priority` | enum | no | `none`, `low`, `medium`, `high` |
| `scheduled` | date | no | Intended start date (`YYYY-MM-DD`) |
| `due` | date | no | Promised deadline (`YYYY-MM-DD`); never silently moved |
| `wait_until` | date | no | Deferred until date (`YYYY-MM-DD`) |
| `waiting_on` | string | no | Person, client, or external reason holding up progress |
| `blocked_by` | string[] | no | List of prerequisite task `id` values |
| `tags` | string[] | no | Free lowercase tags for cross-project grouping |
| `resume_note` | string | no | One-line cue for picking the task back up |
| `assignee` | string | no | Reserved for `PH04` / small-team attribution |
| `milestone_id` | string | no | Owning `GizaMilestone` `id` (since `0.3.0`) |
| `repeat` | rule | no | Recurrence rule (since `0.3.0`); absent = one-off |
| `visibility` | enum | no | `private` (default) or `client` (reserved for `PH04` reports) |
| `billable` | bool | no | Reserved for `PH04` time export default (`false` by default) |
| `created_at` | timestamp | yes | UTC ISO-8601 |
| `updated_at` | timestamp | yes | UTC ISO-8601 |
| `completed_at` | timestamp | no | Set when transitioning to `done` or `cancelled` |
| `disk_hash` | uint64 | derived | Content hash at load time for external-conflict checks |
| `unknown_fields` | kv list | no | Preserved verbatim on save |
| `body` | string | no | Freeform Markdown body |

### `GizaMilestone` (`0.3.0`)

One file per milestone under `milestones/<id>.md`:

| Field | Type | Required | Notes |
| --- | --- | --- | --- |
| `id` | string | yes | Stable identifier (e.g. `m-20270131-001`) |
| `project_id` | string | no | Owning project `id` |
| `name` | string | yes | Human-readable display title |
| `baseline_date` | date | no | Original target when the milestone was set; never rewritten by forecast edits |
| `target_date` | date | no | Current forecast date |
| `condition` | string | no | Free-text completion condition (human judgement; never auto-evaluated) |
| `status` | enum | yes | `open`, `done`, `dropped` |
| `visibility` | enum | no | `private` (default) or `client` (reserved for `0.3.2` reports) |
| `unknown_fields` | kv list | no | Preserved verbatim on save |
| `notes` | string | no | Freeform Markdown body |

Milestone progress is derived at query time over tasks whose
`milestone_id` names the milestone: total/open/done/cancelled counts;
**explicit completions** are tasks in state `done` (cancelled tasks
never count as completions); **scope growth** is tasks created after
`baseline_date` (tasks created on or before it are the baseline scope);
**slip** is `target_date` − `baseline_date` in days (positive = the
forecast moved later, negative = pulled in), shown only when both
dates are present. An open milestone with `target_date` before today
is overdue. A task whose `milestone_id` does not resolve is a
workspace-check issue, as is a milestone whose `project_id` does
not resolve.

### Recurrence (`0.3.0`)

A task's optional `repeat` header holds one rule:
`<mode> <count><unit>`, where mode is `fixed` or `after-done`,
count is a positive integer, and unit is `d` (days), `w` (weeks,
i.e. 7 days per count), or `mo` (calendar months). Anything else
is a parse error.

Two optional headers carry recurrence bookkeeping:
`repeat_anchor: YYYY-MM-DD` is the cadence origin, set from
`scheduled` (else `due`) when the rule is created and copied
verbatim to every successor, so a clamped February 28 in a
January 31 series still schedules March 31 (B1). Editing
`scheduled`/`due` or changing the rule re-anchors from the new
dates; clearing the rule clears the anchor; unrelated edits keep
it. `repeat_of: <id>` on a successor names its source task.

Completing the task (open → `done` only; cancelling never repeats
it, and completing an already-done task never spawns a second
successor) creates exactly one successor task with a fresh ID in
state `next`, carrying the title, project, priority, tags,
assignee, milestone, visibility, billable flag, and the same
`repeat` rule. The successor does not inherit `blocked_by`,
`waiting_on`, `wait_until`, `resume_note`, body, or
`completed_at`. It needs an anchor date: `scheduled` if set,
otherwise `due`; with neither, completion is refused rather than
silently losing the recurrence.

- **`fixed`:** occurrences fall on the anchor cadence
  `anchor + k × interval` for k = 0, 1, 2, … (month arithmetic keeps
  the anchor's day-of-month, clamped to the month's last day, so
  Jan 31 → Feb 28 → Mar 31 does not drift). The successor's
  occurrence is the first cadence date **strictly after** the
  completion date: completing on an occurrence date moves past it,
  and missed occurrences collapse into that single next occurrence
  — no backlog of successors is created.
- **`after-done`:** the successor's occurrence is the completion
  date plus one interval (month-end clamp as above).

`due` moves with `scheduled`: the successor's `due` keeps its
day offset from its `scheduled` (when only `due` is set, `due` is
the anchor). The successor is created in the workspace by the
completion helper; callers save it like any other task.

Completion is idempotent across failed saves (B2): front ends
save the successor before the original, so a failed successor
save leaves the original open on disk. A crash between the two
saves is healed by retrying completion, which reuses the linked
successor instead of spawning a second one; likewise retrying
`done` on an already-done recurring task whose successor is
missing spawns it, dated from the retry date (`fixed` stays on
the anchor cadence, `after-done` counts from the retry).
Successors written before `repeat_of` existed are recognized by
title, rule, milestone, and computed dates, and gain the link on
their next save. Deleting a successor and retrying `done`
recreates it.

### Time entries (`0.3.1`)

- **`GizaTimeEntry`:** `id` (`e-YYYYMMDD-NNNN` from the start date),
  `task_id` (optional), `project_id` (optional), `start` (UTC
  timestamp), `end` (UTC timestamp, empty while running), `billable`
  (bool), `note`, `exported_at` (optional receipt timestamp),
  `revision` (int, starts at 1, bumped on every correction).
- An entry belongs to the ledger month of its `start`
  (`time/<YYYY-MM>.tsv`); a correction that moves `start` across a
  month boundary moves the entry with it. Saving rewrites the whole
  affected month file(s) atomically, with the same conflict checks
  as task files.
- At most one entry per workspace is running (empty `end`) at a
  time: starting a second timer is refused, naming the running
  entry. Stopping sets `end`; corrections may set any field
  (`start`, `end`, `task_id`, `project_id`, `billable`, `note`) and
  bump `revision` without clearing `exported_at`, so a re-export of
  a corrected entry reconciles as the same ID at a higher revision
  instead of a new billable item.
- `duration_seconds` is derived (`end - start`; running entries
  measure to now) and is never stored.

### Bookkeeping export (`0.3.1`, contract version 1)

Export writes stopped entries only (running entries are excluded),
selected by start date, sorted by (`start`, `id`). CSV and JSON
carry the same columns in the same order:

`id`, `task_id`, `project_id`, `start`, `end`, `billable`,
`duration_seconds`, `revision`, `exported_at`, `note`

`exported_at` in an export is the export's own receipt timestamp,
also stamped onto each included entry; the JSON form wraps the
entries as `{"contract": 1, "exported_at": ..., "entries": [...]}`.
Re-exporting after a correction emits the same entry IDs with
higher `revision` values, which is how the bookkeeping program
reconciles corrections without duplicate billing. Invoicing,
rates, taxes, and payments stay outside `tam-giza`.

## Derived availability and views

Views are pure queries over `GizaWorkspace`; none store separate copies.

- **Open task:** `state` is not `done` and not `cancelled`.
- **Blocked:** an open task where at least one ID in `blocked_by` refers
  to an open task (or a missing ID, flagged as a broken link).
- **Deferred:** an open task where `wait_until` is set and
  `wait_until > today`.
- **Effectively Waiting:** an open task where `state == waiting`, OR it
  is Blocked, OR it is Deferred. The Waiting view always displays the
  concrete reason (`waiting_on`, `wait_until`, or blocking task titles).
- **Inbox:** open tasks with `state == inbox`.
- **Today:** open tasks not Effectively Waiting where `state == doing`,
  OR `due <= today`, OR `scheduled <= today`.
- **Next:** open tasks with `state == next` (or `doing`) that are not
  Effectively Waiting.
- **Stale / Aging:** open tasks whose `updated_at` is older than a
  configurable threshold (default 14 days), shown with age in days.
- **WIP count:** number of tasks with `state == doing` (overall and per
  project), compared against `wip_limit` to emit an advisory warning.

## Invariants

1. **Unique IDs:** Every task, project, milestone, and time entry has a
   unique `id` within the workspace. Renaming a title or moving a task
   between projects never changes its `id`.
2. **Acyclic dependencies:** Adding `B` to `A.blocked_by` is rejected
   if `A` is already reachable from `B.blocked_by` (including `A == B`).
3. **Ephemeral row numbers:** Short numbers (`1`, `2`, `3`) shown in
   CLI or TUI lists are display handles only and are never written to
   disk.
4. **No silent data loss:** Unknown header fields and body text are
   carried in memory and written back unchanged when a task is edited.
5. **Derived values stay derived:** Aging, WIP warnings, and effective
   Waiting status are computed at query time and not persisted as stale
   flags.
