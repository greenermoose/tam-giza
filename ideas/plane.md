# Plane

## What it is

TypeScript and Python open-core work tracker with an AGPL community repository. Product docs describe some edition-dependent features. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Adopt (P02, 0.1.x).** Give incoming work a review queue. Accept, defer with a review date, decline, and mark duplicate are clearer outcomes than leaving every request in the active backlog.
- **Consider.** Link duplicate requests to the accepted task so evidence and requester context survive. One title should suffice for capture, with details added while clarifying.
- **Adopt (P02, 0.1.x).** Use one owning project and let views, labels and optional sets cut across it. Plane explicitly distinguishes project ownership from membership in several modules.

## Things to avoid

Reject hidden side effects when dragging across a view. Show whether a drop changes state, assigns a date, or only reorders the list.

## Where to look

- [Intake actions](https://docs.plane.so/core-concepts/intake)
- [Work items](https://docs.plane.so/work-items/overview)
- [Saved views](https://docs.plane.so/core-concepts/views)
- [Community source](https://github.com/makeplane/plane)
