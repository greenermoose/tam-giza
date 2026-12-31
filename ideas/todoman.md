# Todoman

## What it is

Python CLI task editor (ISC) built around iCalendar task files stored in vdir. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Consider.** Keep unsupported properties intact on an edit. Todoman documents preserving unhandled iCalendar fields, which avoids stripping metadata owned by another client.
- **Consider.** Try interoperability with test files from more than one producer. Validate Unicode, all-day dates, time zones, completion and unknown properties before declaring an import/export round trip.

## Things to avoid

Reject assuming that a successful parse proves semantic equivalence. Multi-client tests should check which task semantics survive conversion and which need an explicit warning.

## Where to look

- [Repository README and vdir description](https://github.com/pimutils/todoman)
