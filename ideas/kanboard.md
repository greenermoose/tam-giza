# Kanboard

## What it is

PHP board application (MIT). The documented transitions, task limits and analytics are the relevant design surface. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Adopt (P02, 0.1.x).** Show work in progress as a count against a limit. A visible warning gives a solo operator a prompt to finish existing work before pulling more.
- **Consider.** Retain dated moves when history is required. Kanboard uses column transitions for cumulative flow and distinguishes start-to-finish cycle time from creation-to-finish lead time.
- **Consider.** Treat event-triggered recurrence separately from date recurrence. Kanboard can duplicate a card on a board event, which fits reorder and replenishment workflows.

## Things to avoid

Reject a general automation engine as a prerequisite for recording transitions. Explicit state changes support history and simple metrics with fewer hidden effects.

## Where to look

- [Tasks and recurrence](https://docs.kanboard.org/v1/user/tasks/)
- [Analytics](https://docs.kanboard.org/v1/user/analytics/)
- [Source repository](https://github.com/kanboard/kanboard)
