# Nextcloud Deck and Tasks

## What it is

AGPL-licensed Nextcloud apps for Kanban cards and CalDAV tasks respectively. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Consider.** Keep the phone-facing task contract small. Nextcloud Tasks illustrates widely usable CalDAV task lists, while Deck illustrates project boards with richer card context.
- **Consider.** Validate the mapping between board state, assignee, due date and task completion before promising bidirectional compatibility.

## Things to avoid

Reject assuming two apps share one task model because they live on the same platform. Specify the owner and supported metadata at any interchange boundary.

## Where to look

- [Deck repository and feature list](https://github.com/nextcloud/deck)
- [Tasks repository and CalDAV support](https://github.com/nextcloud/tasks)
