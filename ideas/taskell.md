# taskell

## What it is

Archived BSD-3-Clause Haskell terminal Kanban with Markdown board files. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Adopt (P02, 0.1.0).** Make the raw project text legible in an ordinary editor. taskell illustrates a useful fallback when the original binary or integrations stop being maintained.
- **Adopt (P02, 0.1.0).** Canonicalize timestamps and formatting so moving between time zones or machines does not rewrite unrelated lines.

## Things to avoid

Reject user preferences that silently redefine how persistent files parse. taskell warns that changing its Markdown syntax settings can make older boards unreadable. Prefer a versioned grammar and deliberate migration.

## Where to look

- [Source README and Markdown format settings](https://github.com/smallhadroncollider/taskell)
