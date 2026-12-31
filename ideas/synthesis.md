# Project management ideas for tam-giza

The strongest starting point is a small offline workflow built around one
task record. Capture work in the inbox, choose the next action, see what is
due or blocked, and leave enough context to resume later. A project report
and a time export extend that workflow to client work while keeping the
working files local.

These design choices implement Fred's 2026-12-30 decisions in
[P01](../plans/P01-research-and-requirements.md) and map to
[P02](../plans/P02-core-and-tui.md), [P03](../plans/P03-window-mode.md)
and [P04](../plans/P04-small-business.md). The supplied catalog and
companion CSV, named `open-source-project-management-programs-2026-12-30`,
provide the broader market coverage (including §8's checklist, §9.2's
partial-verification register, and Appendix A's Tamlinux implications).
The linked project notes check specific behaviors against upstream
documentation and repositories. Product editions vary, and the starter
note (`projectpier.md`) is not relied upon for any adopted design. No
programs were installed or run, and no upstream code was taken.

## First to prototype (P02 / 0.1.x and P03 / 0.2.x)

| Idea | Proposed behavior | Target | Acceptance example | Evidence |
| --- | --- | --- | --- | --- |
| Capture now, clarify later | Require only a title in the inbox. In review, link duplicates, defer to a visible date, or assign a project and next action. Keep a short resume note on the task. | P02 (0.1.x) | Capture a request, defer it, find it in review, and file it under a project without changing its identity. | [Org mode](org-mode.md), [Plane](plane.md), [dstask](dstask.md), [Super Productivity](super-productivity.md) |
| One record across views | Start with a single owning project, stable task IDs, free tags, and cross-project queries. Today, Next and Waiting share the same task records across `--tui`, `--gui`, and CLI subcommands. Keep project context visible in aggregate views. | P02 (0.1.x), P03 (0.2.x) | Edit a task from Today in the TUI and see the same change when opening the project in the GUI. A rename or refile preserves links. | [Taskwarrior](taskwarrior.md), [Vikunja](vikunja.md), [Plane](plane.md), [Taiga](taiga.md), [calcurse](calcurse.md) |
| Explain why work is unavailable | Distinguish intended start (`scheduled`), `due`, and `wait_until`. Show the person or task holding up progress. Start with an advisory WIP warning, aging visibility, and explicit transitions. | P02 (0.1.x) | A task appears in Waiting with its reason, becomes actionable when its predecessor completes, and retains the originally promised due date. | [Taskwarrior](taskwarrior.md), [OpenProject](openproject.md), [Kanboard](kanboard.md) |
| Make the files recoverable | Use readable, versioned one-record-per-file storage and deliberate migration. Test interrupted writes, round-trips, preserved unknown fields, conflict visibility, and a clean restore early. Treat any searchable index as rebuildable. | P02 (0.1.x) | Interrupt a save. The project reopens with either the old valid record or the complete new one. A restored copy preserves IDs, notes and links. | [taskell](taskell.md), [dstask](dstask.md), [Fossil](fossil.md), [Todoman](todoman.md), [Ordna](ordna.md), [BeautyTasks](beautytasks.md) |

## Extend after the core is usable (P04 / 0.3.x)

Reserved fields (`client`, `assignee`, `milestone`, `visibility`, `billable`)
are carried in the core schema from `0.1.0` so these layers attach cleanly
without breaking earlier files. Invoicing, rates, taxes and payments stay
in Tamlinux's planned bookkeeping software.

- **Planning and history.** A milestone needs a name, a date and a clear
  completion condition. Show original commitments separately from the
  forecast. If scheduling later propagates dates, preview affected tasks.
  Measure progress from explicit completion or transitions and label any
  interval metric. A scope that grew mid-project can make raw completion
  percentages misleading. [TaskJuggler](taskjuggler.md),
  [OpenProject](openproject.md), [Kanboard](kanboard.md),
  [Leantime](leantime.md)
- **Time entry and handoff.** Store elapsed work as correctable intervals
  with stable entry IDs. Start with explicit correction and review, then
  export a dated selection with a repeatable schema. Keep measured
  duration, billing duration and payments distinct. Check that one
  corrected or re-exported entry is reconciled without duplicate billing.
  [Timewarrior](timewarrior.md), [Kimai](kimai.md), [ERPNext](erpnext.md),
  [Odoo](odoo.md)
- **Client updates.** Preview a dated report containing selected
  milestones, completed work, next work and client decisions needed.
  Test with a project that contains private notes, an internal cost and
  two clients. Verify that the preview and result exclude all three
  kinds of unrelated information. [GanttProject](ganttproject.md),
  [Leantime](leantime.md), [Odoo](odoo.md)
- **Interchange.** Treat the native format as the full recovery path,
  simple line import as an on-ramp, and VTODO as a standards-oriented
  projection for dates, tasks and completion. Prove behavior with all-day
  and timed dates, Unicode and unknown properties. State clearly which
  metadata each export represents. [todo.txt](todo-txt.md),
  [Todoman](todoman.md), [Nextcloud Tasks](nextcloud.md),
  [Vikunja](vikunja.md)
- **Customization.** Start with stable typed fields and useful presets.
  Consider configurable fields when users can name a recurring field
  they need in both capture and reporting. [Redmine](redmine.md)

## Questions the examples help answer

- **Several sets or several owners?** Plane documents one owning project
  and several module memberships. OpenProject distinguishes linking and
  containment. Start with one owning project and use labels or queries
  for overlap. Prove the permission and billing semantics of genuine
  multi-project ownership before adding it.
- **Which recurring task?** Fixed calendar cadence, repeat after
  completion and repeat when a board event occurs solve different jobs.
  Calendar recurrence needs rules for missed occurrences and month-end.
  Event recurrence needs deduplication if a transition can be retried.
  [Org mode](org-mode.md), [Kanboard](kanboard.md)
- **Which collaboration model?** For the first plain-file trial, define
  what happens when two editors touch the same record. Exported client
  updates can be tested independently. Simultaneous team editing, access
  controls and a live portal would require separate product decisions.
  [dstask](dstask.md), [Plane](plane.md), [Odoo](odoo.md)

## Trial project

Use a small client job that spans several days, one pending client
decision, one personal errand, a refiled task, one blocked task, and a
weekly recurring task. Record two work intervals for the job, correct
one after a missed stop, and preview both a client update and a time
export. Close and reopen the project in both interfaces. Restore it
from a fresh copy of the working files. This exercises the daily
loop, calendar semantics, shared record model and handoff boundaries
with one dataset.

## Plain-file design comparisons

| Shape | Benefit | Failure case to exercise |
| --- | --- | --- |
| One list with lightweight metadata, as in [todo.txt](todo-txt.md) | One small file is easy to copy, review and edit without the app. | Concurrent changes land on the same list. Distinct tasks with equal text still need distinct identities. |
| One record per task, as in [dstask](dstask.md) and [Ordna](ordna.md) | Independent tasks usually change in independent files. A stable filename makes per-task history easy to find. | Rename, archive, move and delete must preserve links or show what broke. Two edits to the same record still need a conflict policy. |
| Structured text with separate notes, as in [BeautyTasks](beautytasks.md) | An app can change state or a date while leaving the user's prose intact. | Repeated saves should preserve unknown fields, meaningful whitespace and the body of the note. |
| History with a derived view, as in [Fossil](fossil.md) and [git-bug](git-bug.md) | The current view can be rebuilt while retaining prior decisions. | A complete backup must include history and any attached records. Publishing to an external tracker is a separate action from saving locally. |

For external imports, preview converted records and show discarded or
unmapped fields. [TaskLite](tasklite.md) retains source metadata, while
[hledger](hledger.md) shows why overlapping input without source IDs is
difficult to reconcile. Test importing the same batch twice, adding two
legitimate entries with identical timestamps, and correcting one previously
imported entry. A confirmation screen should identify which records will be
created, updated, skipped or held for review.
