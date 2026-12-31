# TaskLite

## What it is

Local Haskell and SQLite task manager with query and import/export commands. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Consider.** Retain unmapped source metadata when fidelity is useful. TaskLite documents preserving imported JSON alongside mapped fields. For a client project, first decide which extra fields are safe to retain.
- **Consider.** Offer a clear quick-capture verb and machine-readable output. Use stable typed fields for basic reporting and identify export formats separately from canonical storage.

## Things to avoid

Reject needing raw SQL or arbitrary hooks for core queries. Basic status and date predicates should be available from either interface.

## Where to look

- [CLI usage and import/export mappings](https://tasklite.org/cli/usage)
- [Hook reference](https://tasklite.org/cli/hooks/main.html)
