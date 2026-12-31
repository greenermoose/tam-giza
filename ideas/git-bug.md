# git-bug

## What it is

Go distributed bug tracker using Git objects and explicit bridges to other issue systems. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Consider.** Keep import and publication as separate operations. An offline task can carry its external issue reference while outbound writes remain individually visible and intentional.
- **Consider.** When comparing a bridge, test offline edit, external edit, reimport and duplicate detection. Include direction and source in any review of proposed changes.

## Things to avoid

Reject Git objects as the only copy of the user's readable task data. The bridge design is useful as a later comparison for reconciliation.

## Where to look

- [Repository, offline interfaces and bridges](https://github.com/git-bug/git-bug)
