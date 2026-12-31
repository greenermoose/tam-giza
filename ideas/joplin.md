# Joplin

## What it is

TypeScript notes and to-do application (AGPL client). Server terms are separate. Evidence is from the upstream references below. No runtime trial.

## Ideas worth taking

- **Consider.** Distinguish a complete native archive from a convenient Markdown export. Joplin's JEX retains metadata alongside notes and notebooks, illustrating why human-readable export and full recovery need separate tests.
- **Consider.** Include resources needed for restoration and explicitly exclude unrelated credentials.

## Things to avoid

Reject a folder of rendered notes as proof that all metadata, attachments and relationships can be restored.

## Where to look

- [Import and export guide](https://joplinapp.org/help/apps/import_export/)
- [Source repository](https://github.com/laurent22/joplin)
