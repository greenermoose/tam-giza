# Keys in tam-giza

The [Tamlinux keybinding standard](https://github.com/greenermoose/tam-idol/blob/dev/keys/keybindings.md)
defines the shared keys. The action context is `tam-giza.default`.
Run `tam-giza --binds` to print the effective bindings. The same
keys work in both `--tui` and `--gui` (verified byte-for-byte).

## Views and movement

Tabs across the top: Inbox, Today, Next, Waiting, Projects, Stale,
Search.

| Keys | Action |
| --- | --- |
| `Alt+1` to `Alt+7` | Go to the numbered tab |
| `Alt+N`, `Alt+P` | Next or previous tab |
| `Up`, `k` | Move up (in detail: scroll up) |
| `Down`, `j` | Move down (in detail: scroll down) |
| `PageUp`, `b` | Page up |
| `PageDown`, `Space` | Page down |
| `Home` | First row or line |
| `End` | Last row or line |
| `Left`, `Right` | Scroll the detail sideways |
| `Tab`, `Shift+Tab` | Open detail, or back to the list |

## Tasks

| Keys | Action |
| --- | --- |
| `Ctrl+N` | New task: type a title, it lands in the inbox |
| `Enter` | Open the task detail; in Projects, filter by that project |
| `e` | Clarify / edit: prompts for state, project, priority, dates, waiting on, resume note, tags |
| `d` | Mark done (reports anything unblocked) |
| `x` | Cancel the task, after asking |
| `r` | Edit the one-line resume note |
| `Shift+B` | Edit the body in `$EDITOR` (`--tui`) or modal editor (`--gui`) |
| `Shift+R` | Reload the workspace from disk, discarding unsaved edits |
| `t` | Start the timer on the selected task (one timer at a time) |
| `Shift+T` | Stop the running timer |

In the clarify prompts, Enter keeps the seeded value, a blank
answer clears an optional field (project, dates, waiting on,
resume note, tags), and Escape abandons the whole edit.
`Ctrl+K` clears the prompt line. If a file changed on disk while
you were editing, tam-giza asks before overwriting: Yes saves a
conflict copy next to the task and reloads the changed file.

## Finding things

| Keys | Action |
| --- | --- |
| `Ctrl+F`, `/` | Search prompt; results open in the Search tab |
| `Escape` | Back: close the detail, or clear the project filter |

## Program

| Keys | Action |
| --- | --- |
| `g`, `Ctrl+G` | Guide to these keys |
| `Ctrl+E` | Commands menu, with a filter |
| `Ctrl+P` | Pause: stop the program from the terminal |
| `q`, `Ctrl+Q` | Quit |

## Your own keys

Put bindings in `~/.config/tamlinux/keys/tam-giza.keys`. For
example:

```text
include standard
bind tam-giza F6 reload
```

The last definition of a key wins. Changes apply to a running
tam-giza through `tam-keys reload tam-giza`; a key file error
leaves the previous keys in effect.
