# Nextcloud Tasks

## What it is

AGPL task list app that uses CalDAV to expose task lists to other clients. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Consider.** Use standard task lists as a way to connect with existing calendar clients without building a companion phone app.
- **Consider.** Keep import and export tests for nested items, related UIDs and completion progress so behavior is measured across clients.

## Things to avoid

Reject promising that an entry will carry board position, private notes and attachments to every CalDAV client.

## Where to look

- [Source README and CalDAV feature list](https://github.com/nextcloud/tasks)
- [iCalendar standard](https://www.rfc-editor.org/rfc/rfc5545.html)
