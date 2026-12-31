# Ordna

## What it is

Local-first Git-backed board with terminal, browser and command interfaces. The interest here is the documented choice of storage modes. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Adopt (P02, 0.1.0).** Use a task file with a stable ID for whole-record recovery and low-conflict diffs. Compare two different-task edits with a concurrent edit to the same task.
- **Adopt (P02, 0.1.0).** Prefer one plain default storage contract. Ordna's comparison shows that Git-backed alternatives trade off per-task history, storage and how changes travel.

## Things to avoid

Reject multiple interchangeable storage modes while the project format is still being proven. A user should know exactly what to copy and how to open it again.

## Where to look

- [README and storage mode comparison](https://github.com/FreHilm/ordna)
