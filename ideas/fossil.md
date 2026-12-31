# Fossil

## What it is

Distributed version control with tickets and wiki in the project repository (BSD-2-Clause). The ticket internals are documented. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Consider.** Explore a portable project backup that retains history and reference material. Fossil derives searchable ticket views from the changes stored in the repository.
- **Consider.** If attributable change history becomes necessary, decide which values append and which replace. Fossil uses that distinction for comments and status respectively.
- **Adopt (P02, 0.1.0).** Keep record IDs independent of file location and title so links survive moves and renames.

## Things to avoid

Reject copying the entire distributed artifact system into the first release. Index rebuild, export and clean restoration are useful tests even with a simpler format.

## Where to look

- [Ticket internals](https://fossil-scm.org/home/doc/cad57db9/www/tickets.wiki)
- [Artifact format](https://fossil-scm.org/home/doc/a55fd045/www/fileformat.wiki)
