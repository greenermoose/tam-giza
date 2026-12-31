# Tasks.org

## What it is

GPL Android task app. Upstream documents offline use, recurrence and per-sync-provider support. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Consider.** Document what actually travels between clients. Tasks.org publishes a per-provider matrix that distinguishes supported and missing metadata.
- **Consider.** Make recurring tasks and recurring reminders distinct. Show whether the next date follows the original cadence or the completion date.

## Things to avoid

Reject using support for CalDAV as shorthand for identical behavior everywhere. Verify nested tasks, reminders and completion with a named second client.

## Where to look

- [Sync behavior and metadata matrix](https://tasks.org/docs/sync/)
- [Recurrence and reminders](https://tasks.org/docs/recurrence/)
- [Source repository](https://github.com/tasks/tasks)
