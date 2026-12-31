# khal and vdirsyncer

## What it is

Python calendar UI and separate sync utility. The projects publish their filesystem interchange format. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Consider.** Separate local storage and optional remote transport. Vdir uses one iCalendar object per calendar item file, making filesystem-level handling straightforward.
- **Consider.** Keep extension fields and attachments in backups when their semantics depend on multiple files. Test edit and deletion behavior separately before adding remote sync.

## Things to avoid

Reject assuming a filesystem mirror alone can reconcile two concurrent edits. A standards-based format and a conflict policy solve different problems.

## Where to look

- [Vdir storage format](https://vdirsyncer.pimutils.org/en/stable/vdir.html)
- [khal repository](https://github.com/pimutils/khal)
- [vdirsyncer repository](https://github.com/pimutils/vdirsyncer)
