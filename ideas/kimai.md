# Kimai

## What it is

PHP/Symfony timesheet and billing tool with an AGPL core and separately licensed extensions. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Adopt (P04, 0.3.1).** Give machine imports a stable column contract. Keep human summaries separately formatted. Kimai specifically advises pinning a custom column selection for automated imports.
- **Consider.** Keep raw intervals and apply a named rounding policy only where needed. Record which duration was exported so the recipient can reconcile totals.
- **Adopt (P04, 0.3.1).** Consider an export receipt that remembers included entries. Kimai marks exported records and excludes them from subsequent selections by default. A receipt can also support an intentional repeat export without losing an audit trail.

## Things to avoid

Reject marking time as billed merely because a file was written. Export and receipt of payment are different events.

## Where to look

- [Exports and exported entries](https://www.kimai.org/documentation/export.html)
- [Rounding](https://www.kimai.org/documentation/rounding.html)
- [Source repository](https://github.com/kimai/kimai)
