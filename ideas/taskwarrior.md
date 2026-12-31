# Taskwarrior

## What it is

Personal CLI task engine (MIT). The upstream task representation and export docs specify the data behavior. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Adopt (P02, 0.1.0).** Give tasks persistent IDs and use short row numbers as UI handles. Keep links, import matching and external references on persistent IDs even when a report reorders rows.
- **Adopt (P02, 0.1.x).** Distinguish due dates, scheduled dates and wait-until dates. Derive blocked and ready views from explicit relationships and dates. A hidden task needs a discoverable waiting view.
- **Consider.** Provide filtered JSON export and keep computed values identified as such. Taskwarrior exports display IDs and urgency even though they are derived.

## Things to avoid

Reject a default composite urgency score. An explicit order and visible reasons for readiness are easier to inspect. The upstream CLI manual also documents a duplicate-generation workaround for recurring tasks on multiple clients.

## Where to look

- [Task representation](https://taskwarrior.org/docs/task/)
- [CLI reference](https://taskwarrior.org/docs/man/task.1/)
- [Export](https://taskwarrior.org/docs/commands/export/)
