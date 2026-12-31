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
- `milestones`: array of `GizaMilestone` (empty until `PH04`).
- `time_entries`: array of `GizaTimeEntry` (empty until `PH04`).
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
| `milestone_id` | string | no | Reserved for `PH04` milestone linkage |
| `visibility` | enum | no | `private` (default) or `client` (reserved for `PH04` reports) |
| `billable` | bool | no | Reserved for `PH04` time export default (`false` by default) |
| `created_at` | timestamp | yes | UTC ISO-8601 |
| `updated_at` | timestamp | yes | UTC ISO-8601 |
| `completed_at` | timestamp | no | Set when transitioning to `done` or `cancelled` |
| `disk_hash` | uint64 | derived | Content hash at load time for external-conflict checks |
| `unknown_fields` | kv list | no | Preserved verbatim on save |
| `body` | string | no | Freeform Markdown body |

### Reserved `PH04` entities

- **`GizaMilestone` (`0.3.0`):** `id`, `project_id`, `name`,
  `baseline_date`, `target_date`, `condition`, `status`
  (`open`, `done`, `dropped`), `visibility`, `unknown_fields`, `notes`.
- **`GizaTimeEntry` (`0.3.1`):** `id` (stable entry ID), `task_id`
  (optional), `project_id`, `start` (UTC timestamp), `end` (UTC
  timestamp, empty while running), `billable` (bool), `note`,
  `exported_at` (optional receipt timestamp), `revision` (int, bumped
  on correction so re-exports reconcile cleanly).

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
