# B1 — Fixed monthly cadence drifts after a short month

- **Status:** Fix available
- **Severity:** medium
- **Affected versions:** 0.3.0 (`b0cf5eb`)
- **Fixed in:** `71615f5` (dev)
- **Reported:** 2027-01-01, 0.3.0 trial

## What happens

A January 31 task with `fixed 1mo` correctly spawns a February 28
successor. Completing that successor schedules the next task for March 28.

## What should happen

The March task falls on March 31, preserving the original day of the
month as specified in [the data model](../arch/data-model.md#recurrence-030).

## Steps to reproduce

Run in a fresh scratch workspace.

```sh
w=$(mktemp -d)
tam-giza -w "$w" init
tam-giza -w "$w" --today 2027-01-31 add --state next --scheduled 2027-01-31 \
  --due 2027-02-02 --repeat 'fixed 1mo' 'Submit timesheet'
tam-giza -w "$w" --today 2027-01-31 done t-20270131-0001
tam-giza -w "$w" --today 2027-02-28 done t-20270131-0002
tam-giza -w "$w" show t-20270228-0001
```

The last command prints `scheduled: 2027-03-28` and
`due: 2027-03-30`. The expected dates are March 31 and April 2.

## Cause

`giza_repeat_next` takes the current task's scheduled date as the
anchor. The February task only carries the clamped date, so March's
calculation starts from day 28.

## Fix and verification

Fixed in `71615f5`. Tasks now carry a `repeat_anchor:` header (the
cadence origin date), set from scheduled (else due) when the rule
is created or re-anchored and copied verbatim to successors;
`giza_repeat_next` runs the fixed cadence from the anchor, falling
back to scheduled/due for legacy tasks without one. Editing
scheduled/due or the rule re-anchors; unrelated edits keep the
anchor. A legacy successor already clamped to Feb 28 without an
anchor keeps its drifted cadence — the original day is not
recoverable from the clamped date alone.

Verified 2027-01-01 against `build/tam-giza` at `71615f5`: the
reproducer above now prints `scheduled: 2027-03-31` and
`due: 2027-04-02`. Regression coverage: `test_query` anchored
Feb 28 case, `test_cli` B1 chain through the Apr 30 clamp;
`make test` and `make sanitize` pass.
