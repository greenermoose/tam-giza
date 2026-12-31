# Timewarrior

## What it is

C++ command-line interval tracker (MIT), often used with Taskwarrior. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Adopt (P04, 0.3.1).** Treat a timer as a way to capture editable intervals. Support a mundane correction workflow for a missed stop, an incorrect assignment, and a forgotten block of work.
- **Consider.** Make starting or completing work interact predictably with the timer. Timewarrior’s Taskwarrior hook shows the convenience of tracking state changes while leaving interval reporting in another component.
- **Adopt (P04, 0.3.1).** Use a stable task ID as the optional join key for a time entry. Preserve the description recorded at export for readability if a task is renamed later.

## Things to avoid

Reject a running toggle as the only source of duration. A sleep/wake cycle, missed click or changed system clock should leave the actual entries reviewable.

## Where to look

- [Interval corrections](https://timewarrior.net/docs/corrections/)
- [Taskwarrior integration](https://timewarrior.net/docs/taskwarrior/)
- [Source repository](https://github.com/GothenburgBitFactory/timewarrior)
