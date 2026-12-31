# GitLab Community Edition

## What it is

Open-core software forge, with an MIT community edition. The scoped labels design below comes from its paid tiers. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Consider.** Use an exactly-one state or priority and allow independent free tags. GitLab enforces this for scoped labels by replacing the earlier value in the same scope.
- **Consider.** Keep external reference links to code artifacts searchable. A task about a release can identify the merge or build without copying its contents.

## Things to avoid

Reject treating tier-specific behaviors as Community Edition features. Preserve exclusive core fields directly instead of encoding them in punctuation that users can mistype.

## Where to look

- [Labels and tier boundary](https://docs.gitlab.com/user/project/labels/#scoped-labels)
- [Community Edition repository](https://gitlab.com/gitlab-org/gitlab-foss)
