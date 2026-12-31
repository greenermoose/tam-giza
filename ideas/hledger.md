# hledger

## What it is

Open-source plain-text accounting application. This is an adjacent comparison for machine interchange. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Adopt (P04, 0.3.2).** Preview converted rows before writing them. Keep the mapping from external CSV fields reviewable so a user can identify a misread date or unit.
- **Adopt (P04, 0.3.1).** Use stable source entry IDs when available. hledger explains why a date-based checkpoint for overlapping imports cannot reliably deduplicate arbitrary records. Test equal timestamps and retried imports explicitly.

## Things to avoid

Reject identifying a billable interval solely by day and duration. Separate work can have identical values, even when a retry should have no effect.

## Where to look

- [CSV import tutorial](https://hledger.org/import-csv.html)
- [Import implementation documentation](https://github.com/hledgerorg/hledger/blob/main/hledger/Hledger/Cli/Commands/Import.md)
