# Org mode

## What it is

Plain-text planning and writing environment built in Emacs Lisp (GPL-3.0-or-later). Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Adopt (P02, 0.1.x).** Make quick capture and later filing separate actions. A one-line inbox entry can gain project, date and context during review.
- **Adopt (P02, 0.1.x).** Generate an agenda across source files and let the user jump back to the originating item. Keep clock history reachable even when the main view hides detail.
- **Adopt (P04, 0.3.0).** Choose recurrence semantics explicitly. Org distinguishes fixed cadence, moving to the next future slot and repeating relative to completion.

## Things to avoid

Reject arbitrary executable configuration as a dependency for opening project data. Keep repeat and date semantics explainable with visible controls and examples.

## Where to look

- [Org mode compact guide](https://orgmode.org/orgguide.html)
- [Repeated tasks](https://orgmode.org/manual/Repeated-tasks.html)
