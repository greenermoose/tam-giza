# TaskJuggler

## What it is

Text-based Ruby scheduler (GPL-2.0) for tasks, allocations, constraints and generated reports. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Adopt (P04, 0.3.0).** Keep original commitments and current forecasts available simultaneously. TaskJuggler demonstrates a plan scenario and a derived scenario with only changed inputs specified.
- **Consider.** Show provenance for a date. Users should distinguish a manual commitment, a forecast from a predecessor, and work already performed.
- **Consider.** Separate schedule inputs from generated reports. A useful comparison can start with planned and current milestone dates before introducing resource allocation.

## Things to avoid

Reject a scheduling solver as the price of admission to projects. Resource calendars, duration estimates and dependencies all require data entry and error handling.

## Where to look

- [Scheduling and scenario tutorial](https://taskjuggler.org/tj3/manual/Tutorial.html)
- [Actuals and day-to-day updates](https://taskjuggler.org/tj3/manual/Day_To_Day_Juggling.html)
