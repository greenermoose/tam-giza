# OpenProject

## What it is

Open-core Rails and TypeScript project management suite (GPL-3.0 community edition). Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Consider.** Separate containment, related references, blocking closure and schedule precedence. OpenProject gives each a distinct operation, including inverse links that explain the effect at either endpoint.
- **Consider.** Expose automatic date propagation as a deliberate scheduling mode. Show which dates will change before applying a move that affects successors.
- **Consider.** Use one work package as the editable object behind the table and Gantt chart. Keep milestones visible as named commitments.

## Things to avoid

Reject silent downstream rescheduling. Even when a dependency has an automatic rule, an externally agreed due date should remain legible, with any resulting conflict surfaced.

## Where to look

- [Work package relations and hierarchies](https://www.openproject.org/docs/user-guide/work-packages/work-package-relations-hierarchies/)
- [Gantt charts](https://www.openproject.org/docs/user-guide/gantt-chart/)
