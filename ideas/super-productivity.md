# Super Productivity

## What it is

Local-capable task planner and timer (MIT). The integration guide describes offline behavior and data boundaries. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Adopt (P04, 0.3.1).** Keep daily execution together with time entry. Make it fast to move a captured item into today's work and start timing it from the same view.
- **Consider.** Represent external issues with provider and stable remote ID. Keep local work usable offline and show whether imported state may be stale.
- **Consider.** Separate secrets from ordinary project files and exports. The documented inclusion of provider tokens in optional backup and sync illustrates why that boundary matters.

## Things to avoid

Reject ongoing connector polling as core behavior. Explicit import or links are a smaller first step and make the offline contract easy to understand.

## Where to look

- [Integration guide](https://super-productivity.com/use-cases/integrations/)
- [Source and license](https://github.com/super-productivity/super-productivity)
