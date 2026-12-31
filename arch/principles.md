# tam-giza principles

These rules shape every later design document. When a design breaks
one, either the design changes or this file does, with Fred's decision.

## One core, two front ends

The core knows projects, tasks, people, dates and the file format, and
draws nothing. Two front ends sit on it:

- `--tui` uses libtam-tui and runs in tam-balm, on a text console, or in
  any terminal;
- `--gui` is a tam-atom window on tam-pane.

Both offer the same actions with the same keys, and an action works
the same way in each. Anything the core cannot test without a screen is
a sign that it belongs in a front end.

```
core (projects, tasks, file format)
  +-- tui/  libtam-tui: tam-balm, terminals
  +-- gui/  tam-atom: tam-pane window
```

## Your data, in plain text

Projects live in plain-text files on the user's own computer: readable
without tam-giza, easy to back up, and easy for Git to compare. No
server, no account, no daemon, no network needed. Saving is atomic, so
a crash never leaves a half-written file.

## Small, fast, the same everywhere

- C17, following [the Tamlinux C coding standard](https://github.com/greenermoose/tam-idol/blob/dev/arch/c-coding-standard.md).
- Links only the C library, libtam (with libtam-tui) and tam-atom, all
  static. Nothing else, ever, without a decision from Fred.
- Starts at once and uses little memory, on the oldest machine Tamlinux
  supports.
- Builds and runs the same on Alpine, Arch, Gentoo and Void, with glibc
  or musl.
- The Makefile follows [the Tamlinux Make standard](https://github.com/greenermoose/tam-idol/blob/dev/arch/make-standard.md);
  scripts and tests that are not C are Lua 5.5.

## Keyboard first

Every action has a key, following the
[Tamlinux keybinding standard](https://github.com/greenermoose/tam-idol/blob/dev/keys/keybindings.md).
The mouse helps in the window but is never required.

## Built for one person or a few

tam-giza serves a solopreneur or a small business, not an enterprise.
When a feature only makes sense for a large organisation, leave it out.
