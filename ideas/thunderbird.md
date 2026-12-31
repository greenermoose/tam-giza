# Thunderbird Calendar and Tasks

## What it is

MPL desktop mail client with calendar and task handling. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Consider.** Keep task and event representations distinguishable on a daily screen. Thunderbird’s calendar help shows the two workflows side by side.
- **Consider.** Use Thunderbird as one interoperability fixture for dated VTODO items. Test an all-day date and a due time independently before attempting to import related events.

## Things to avoid

Reject storing all incoming mail in project files. Preserve a minimal reference or an explicitly chosen excerpt.

## Where to look

- [Calendar and task guide](https://support.mozilla.org/en-US/kb/creating-a-new-event-or-task)
- [Thunderbird source](https://github.com/thunderbird/thunderbird-desktop)
