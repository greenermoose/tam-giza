# Vikunja

## What it is

Go and Vue project/task web app (AGPL community code with a separate Pro feature boundary). Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Consider.** Expose a cross-project view as a saved filter. Use project names in its rows to preserve context, and exercise date filters across midnight and archived projects.
- **Consider.** Keep a portable calendar task export in view. Vikunja documents CalDAV access and exposes saved filter lists through the protocol. An export-first test can establish which dates and task properties travel reliably.

## Things to avoid

Reject using a filter as a privacy boundary for client sharing. Project or record visibility must be applied before any saved filter or export selection.

## Where to look

- [Saved filters guide](https://apps-vikunja-docs.sites.doxbrix.com/organize/saved-filters)
- [CalDAV help](https://vikunja.io/help/caldav/)
- [Community source](https://github.com/go-vikunja/vikunja)
