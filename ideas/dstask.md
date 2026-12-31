# dstask

## What it is

Small Go terminal task manager with Git-backed data and Markdown notes per task (MIT). Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Adopt (P02, 0.1.x).** Keep a task’s working notes alongside its structured fields. The note offers a place for a short resume cue and procedural checklist without promoting each line to a task.
- **Consider.** Let an active context filter display and supply capture defaults. Show the inherited project and tags at the point of capture so a stale context is easy to notice.
- **Adopt (P02, 0.1.0).** Keep unrelated records in separate merge units. Test conflicting edits to the same record separately from edits to different tasks.

## Things to avoid

Reject mandatory Git proficiency for ordinary recovery. dstask sends a same-record conflict back to the underlying repository for manual repair. A project file should remain inspectable and recoverable when Git is absent.

## Where to look

- [Upstream README and source tree](https://github.com/naggie/dstask)
