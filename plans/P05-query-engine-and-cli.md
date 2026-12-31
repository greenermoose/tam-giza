# P05: Query engine and CLI (0.1.1)

- **Status:** not started (draft plan awaiting Fred's approval)
- **Phase:** PH02 (supporting plan for [P02-core-and-tui.md](P02-core-and-tui.md), milestone `0.1.1`)

## Goal

Implement milestone **0.1.1** of `tam-giza` (`plans/P02-core-and-tui.md`):

1. **Pure query engine (`src/core/giza_query.{h,c}`)** over `giza_workspace_t` supporting Inbox, Today, Next, Waiting (with explicit reasons: `state: waiting` / `waiting_on`, `wait_until`, open blocking predecessors, broken `blocked_by` links), Projects (with derived counts and WIP status), Search, Stale/Aging, advisory WIP counts, deterministic ID generation, and workspace integrity checks.
2. **Non-interactive CLI (`src/cli.{h,c}` + `src/main.c`)** with stable exit codes and predictable plain-text or `--tsv` output for scripting and local agents: `add`, `list`, `show`, `done`, `check` (plus `edit` for clarify/refile and `init` for workspace creation — flagged below for review).
3. **Tests**: C17 unit tests (`tests/test_query.c`, also run under `make sanitize`) and Lua 5.5 CLI integration tests (`tests/test_cli.lua`) covering capture, clarify/refile, date filters across midnight, blocking resolution, conflict/read-only exit codes, and workspace validation.
4. **Milestone records**: bump `VERSION` to `0.1.1`, update `ROADMAP.md`, `plans/P02-core-and-tui.md`, `README`, `work/WHATNOW`, add `work/W5-query-engine-and-cli`, and record provenance in the private blame ledger without pushing `tamlinux-private`.

No new dependencies: C17 standard library and static `libtam` (reusing `tam_time.h`, `tam_path_*`, `tam_str_*`, `tam_size_*`, `tam_reallocarray`) only. Scripts/tests use Lua 5.5 (`#!/usr/bin/env lua5.5`).

## User Review Required

> [!IMPORTANT]
> **Three small CLI additions beyond the five listed in P02 (`add`, `list`, `show`, `done`, `check`)**:
> 1. **`tam-giza edit <id> [options]`**: P02 requires `tests/test_cli.lua` to exercise *clarify/refile*, and `arch/requirements.md` describes clarifying inbox items into projects with tags, dates, and blockers. Without `edit`, the CLI can only capture and complete tasks unless callers hand-edit `.md` files.
> 2. **`tam-giza init`**: Thin wrapper around `giza_workspace_create()` so tests and new users can initialize a workspace without hand-creating `giza.conf`, `projects/`, and `tasks/`.
> 3. **`tam-giza check --clean-tmp`**: `arch/file-format.md` explicitly states stray `*.tmp.*` files "can be inspected or cleaned with `tam-giza check`". Cleaning only deletes verified regular files inside the workspace root (`tam_path_is_safe_rel` + `tam_path_join_under` + `lstat` regular-file check).
>
> Please confirm if you want all three included, or if any should be dropped.

> [!NOTE]
> **Default workspace path & date override**:
> - Workspace resolution order: `--workspace <dir>` / `-w <dir>` → `$TAM_GIZA_DIR` → `$XDG_DATA_HOME/tam-giza` → `$HOME/.local/share/tam-giza`.
> - Current date ("today") defaults to the local civil date (`tam_instant_now` + `tam_instant_to_local`), overridable via `--today YYYY-MM-DD` (used for deterministic midnight-boundary tests).
> - Aging (`updated_at` vs `today`) parses the UTC civil date of `updated_at` via `tam_rfc3339_parse` and computes `tam_date_diff_days(today, updated_date, &age_days)` (clamped to `>= 0`). This keeps aging deterministic across timezones and midnight boundaries.

## Open points

- Confirm inclusion of `edit`, `init`, and `check --clean-tmp`.
- Should `list` default to `today` when no view is given? *(Plan assumes yes.)*
- Should `tam-giza check` exit `0` when only advisory WIP warnings are present, and `1` only for structural issues (stray tmp files, cycles, broken links, read-only higher-format records, loader warnings, open archived tasks)? *(Plan assumes yes.)*

## Proposed Changes

### 1. Core Query Engine

#### [NEW] `src/core/giza_query.h`
#### [NEW] `src/core/giza_query.c`

Pure C17 module depending only on `giza_model.h` and `libtam` (`tam_time.h` for proleptic Gregorian date parsing/comparison/day-diff). No I/O, no screen code.

**Key types & constants:**
```c
typedef enum {
    GIZA_VIEW_INBOX = 0,
    GIZA_VIEW_TODAY,
    GIZA_VIEW_NEXT,
    GIZA_VIEW_WAITING,
    GIZA_VIEW_STALE,
    GIZA_VIEW_SEARCH,
    GIZA_VIEW_ALL
} giza_view_t;

/* Bitmask explaining why a task is effectively waiting. */
typedef enum {
    GIZA_WAIT_NONE        = 0,
    GIZA_WAIT_STATE       = 1 << 0, /* explicit state == waiting (see waiting_on) */
    GIZA_WAIT_DATE        = 1 << 1, /* wait_until > today */
    GIZA_WAIT_BLOCKED     = 1 << 2, /* >= 1 open predecessor in blocked_by */
    GIZA_WAIT_BROKEN_LINK = 1 << 3  /* >= 1 missing ID in blocked_by */
} giza_wait_reason_t;

typedef struct giza_wait_info {
    unsigned        reasons;          /* bitmask of giza_wait_reason_t */
    giza_str_list_t open_blockers;    /* IDs of open predecessor tasks */
    giza_str_list_t missing_blockers; /* IDs not found in workspace */
} giza_wait_info_t;

typedef struct giza_task_row {
    const giza_task_t    *task;       /* borrowed from workspace */
    const giza_project_t *project;    /* borrowed, or NULL */
    int64_t               age_days;   /* max(0, today - updated_at date), or -1 if unparseable */
    bool                  overdue;    /* open && due != NULL && due < today */
    bool                  due_today;  /* open && due != NULL && due == today */
    bool                  stale;      /* open && stale_days > 0 && age_days > stale_days */
    giza_wait_info_t      wait;
} giza_task_row_t;

typedef struct giza_query_result {
    giza_task_row_t *items;
    size_t           len;
    size_t           cap;
} giza_query_result_t;

typedef struct giza_query_filter {
    const char *today;          /* required YYYY-MM-DD */
    const char *project_ref;    /* optional project id or slug */
    const char *tag;            /* optional exact tag (case-insensitive) */
    bool        has_state;
    giza_task_state_t state;    /* optional explicit state filter */
    const char *search;         /* optional ASCII case-insensitive substring */
    int         stale_days;     /* < 0 => use ws->stale_days; 0 => disable */
    bool        include_closed; /* applies to SEARCH and ALL */
} giza_query_filter_t;

typedef struct giza_wip_status {
    size_t count;
    int    limit;               /* 0 = disabled */
    bool   exceeded;            /* limit > 0 && count > (size_t)limit */
} giza_wip_status_t;

typedef struct giza_project_row {
    const giza_project_t *project;
    size_t                open_count;
    size_t                doing_count;
    size_t                next_count;
    size_t                waiting_count;
    size_t                done_count;
    size_t                stale_count;
    giza_wip_status_t     wip;
} giza_project_row_t;

typedef struct giza_project_list {
    giza_project_row_t *items;
    size_t              len;
    size_t              cap;
} giza_project_list_t;

typedef enum {
    GIZA_ISSUE_STRAY_TMP = 0,
    GIZA_ISSUE_READ_ONLY_FORMAT,
    GIZA_ISSUE_WARNING,
    GIZA_ISSUE_CYCLE,
    GIZA_ISSUE_BROKEN_BLOCKER,
    GIZA_ISSUE_BROKEN_PROJECT,
    GIZA_ISSUE_ARCHIVED_OPEN
} giza_issue_kind_t;

typedef struct giza_check_issue {
    giza_issue_kind_t kind;
    char             *subject;  /* file path or task/project ID */
    char             *detail;   /* human-readable explanation */
} giza_check_issue_t;

typedef struct giza_check_report {
    giza_check_issue_t *issues;
    size_t              issues_len;
    size_t              issues_cap;
    giza_wip_status_t   overall_wip;
    giza_project_list_t projects; /* for per-project WIP warnings */
} giza_check_report_t;
```

**Functions:**
- Date & state helpers:
  - `bool giza_task_is_open(const giza_task_t *task);` (`state != GIZA_TASK_DONE && state != GIZA_TASK_CANCELLED`)
  - `giza_err_t giza_today_local(char buf[11]);` (uses `tam_instant_now` + `tam_instant_to_local`)
  - `giza_err_t giza_workspace_next_task_id(const giza_workspace_t *ws, const char *date_ymd, char buf[32]);` (scans all active + archived tasks for `t-YYYYMMDD-NNNN`, returns next unused sequence number)
  - `const giza_project_t *giza_workspace_resolve_project_const(const giza_workspace_t *ws, const char *ref);` (matches `id` first, then `slug`)
- Single-task derived status:
  - `giza_err_t giza_task_eval_wait(const giza_workspace_t *ws, const giza_task_t *task, const char *today, giza_wait_info_t *out);`
  - `void giza_wait_info_free(giza_wait_info_t *info);`
  - `giza_err_t giza_query_eval_task(const giza_workspace_t *ws, const giza_task_t *task, const char *today, int stale_days, giza_task_row_t *out);`
  - `giza_err_t giza_find_unblocked_by(const giza_workspace_t *ws, const char *completed_id, const char *today, giza_str_list_t *out_ids);` (tasks listing `completed_id` in `blocked_by` that are open and no longer blocked after completion)
- Queries (view semantics strictly per `arch/data-model.md`):
  - **Inbox:** open && `state == inbox`
  - **Today:** open && `!effectively_waiting` && (`state == doing` || `due <= today` || `scheduled <= today`)
  - **Next:** open && `!effectively_waiting` && (`state == next` || `state == doing`)
  - **Waiting:** open && `effectively_waiting` (`state == waiting` || open blocker || missing blocker || `wait_until > today`)
  - **Stale:** open && `stale_days > 0 && age_days > stale_days`
  - **Search:** substring match (case-insensitive ASCII) across `id`, `title`, `project` (`id`/`slug`/`name`), `tags`, `waiting_on`, `resume_note`, `body`, `assignee`; open only unless `include_closed`
  - **All:** open only unless `include_closed`
  - `giza_err_t giza_query_tasks(const giza_workspace_t *ws, giza_view_t view, const giza_query_filter_t *filter, giza_query_result_t *out);`
  - `void giza_query_result_free(giza_query_result_t *res);`
  - `giza_err_t giza_query_projects(const giza_workspace_t *ws, const char *today, int stale_days, giza_project_list_t *out);`
  - `void giza_project_list_free(giza_project_list_t *list);`
  - `giza_wip_status_t giza_query_wip(const giza_workspace_t *ws);`
- Workspace integrity check:
  - `giza_err_t giza_workspace_check(const giza_workspace_t *ws, const char *today, giza_check_report_t *out);`
  - `void giza_check_report_free(giza_check_report_t *report);`

**Transparent deterministic ordering (no hidden composite urgency score):**
- **Today:** `doing` before non-`doing` → earliest `due` (unset last) → earliest `scheduled` (unset last) → higher `priority` → `id`
- **Next:** `doing` before `next` → higher `priority` → earliest `due` (unset last) → `id`
- **Waiting:** earliest `wait_until` (unset last) → `id`
- **Inbox:** oldest `created_at` → `id`
- **Stale:** largest `age_days` (oldest `updated_at`) → `id`
- **Projects:** status order (`active`, `paused`, `done`, `archived`) → `slug`
- **Search / All:** `id`

**Key edge cases handled:**
- Missing `blocked_by` ID sets `GIZA_WAIT_BROKEN_LINK` and makes the task effectively waiting.
- `blocked_by` referencing only `done` or `cancelled` tasks does *not* block.
- `wait_until == today` is *not* deferred (becomes eligible for Today/Next on that day); `wait_until > today` *is* deferred.
- Invalid `today` returns `GIZA_ERR_INVALID`.
- `stale_days == 0` disables stale flagging; `stale_days < 0` falls back to `ws->stale_days`.
- Overflow-safe array growth with `tam_size_mul` and `tam_reallocarray`.

```mermaid
flowchart LR
    WS["giza_workspace_t"] --> Q["giza_query_tasks / projects / wip / check"]
    Q --> W["giza_wait_info_t (state, wait_until, open blockers, broken links)"]
    Q --> A["age_days via tam_rfc3339_parse + tam_date_diff_days"]
    Q --> CLI["src/cli.c (init, add, list, show, edit, done, check)"]
    CLI --> S["giza_store.c (atomic save, conflict hash, reload)"]
```

---

### 2. Non-Interactive CLI

#### [NEW] `src/cli.h`
#### [NEW] `src/cli.c`
#### [MODIFY] `src/main.c`

**Exit codes (stable contract):**
- `0`: success (`check` clean; advisory WIP warnings alone exit `0`)
- `1`: operational/check failure (I/O error, workspace/task/project not found, parse error, dependency cycle, `check` found structural issues)
- `2`: usage / invalid argument (unknown command/flag, bad date/state/priority/ID/slug, missing required argument)
- `3`: conflict detected (`GIZA_ERR_CONFLICT`)
- `4`: read-only newer format version (`GIZA_ERR_UNSUPPORTED_FORMAT`)

**Global options (accepted before or after subcommand where unambiguous):**
- `-w, --workspace <dir>`: workspace root path (overrides `$TAM_GIZA_DIR` and XDG default)
- `--today <YYYY-MM-DD>`: override current civil date
- `-h, --help`: usage (global or subcommand)
- `-V, --version`: print `tam-giza <VERSION>`

**Subcommands:**
- `tam-giza init`: creates `giza.conf`, `projects/`, and `tasks/` via `giza_workspace_create`; errors if directory already has `giza.conf`.
- `tam-giza add [--id <id>] [--state <s>] [--project <id|slug>] [--priority <p>] [--scheduled <d>] [--due <d>] [--wait-until <d>] [--waiting-on <text>] [--tag <t>]... [--blocked-by <id>]... [--resume-note <text>] [--visibility <v>] [--billable] [--body <text>] [--] <title>`
  - Generates next `t-YYYYMMDD-NNNN` ID (using `--today` date or local today) when `--id` omitted.
  - Prints `<id>\n` to stdout.
  - Prints advisory WIP warning to stderr if `state == doing` and WIP exceeds limit.
- `tam-giza list [inbox|today|next|waiting|projects|stale|search <query>|all] [--project <ref>] [--tag <t>] [--state <s>] [--stale-days <N>] [--include-closed] [--tsv]`
  - Default view: `today`.
  - Human output: ephemeral 1-based row number, persistent ID, state, project slug (or `-`), concise metadata (`due:...`, `sched:...`, `wait:...`, `age:Nd`, waiting reasons, `resume:...`), and title.
  - `--tsv`: stable tab-separated columns with no header clutter (tasks: `row\tid\tstate\tproject\tpriority\tscheduled\tdue\twait_until\tage_days\treasons\ttitle`; projects: `row\tid\tslug\tstatus\topen\tdoing\tnext\twaiting\tdone\tstale\twip_limit\tname`; tabs/newlines in free text sanitized to spaces).
  - Advisory WIP warning printed to stderr when overall or matching project exceeds limit.
- `tam-giza show <id>`: displays full task details (or project details if `<id>` resolves to a project and no task matches), including derived availability, waiting reasons with blocking predecessor titles (or `(missing)`), age, unknown fields, and Markdown body.
- `tam-giza edit <id> [--title <t>] [--state <s>] [--project <ref|none>] [--priority <p>] [--scheduled <d|none>] [--due <d|none>] [--wait-until <d|none>] [--waiting-on <text>] [--resume-note <text>] [--add-tag <t>]... [--remove-tag <t>]... [--add-blocker <id>]... [--remove-blocker <id>]... [--visibility <v>] [--billable <true|false>] [--body <text>]`
  - Refuses edits to read-only higher-format records (exit `4`), refuses dependency cycles (exit `1`), refuses conflicts (exit `3`).
  - Updates `updated_at` (using current UTC timestamp), clears/sets `completed_at` via `giza_task_set_state` when state changes.
  - Prints advisory WIP warning to stderr if over limit.
- `tam-giza done <id> [--cancel]`: transitions task to `done` (or `cancelled`), saves atomically, and prints `<id> -> done` plus any downstream tasks that are now unblocked.
- `tam-giza check [--clean-tmp]`: runs `giza_workspace_check` and prints each issue clearly. With `--clean-tmp`, safely unlinks only regular files listed in `ws->stray_tmps` (checked with `tam_path_is_safe_rel` + `tam_path_join_under` + `lstat`) and re-reports remaining issues. Prints advisory WIP warnings (never causes non-zero exit).

`src/main.c` stays minimal: `tam_install_guard("tam-giza")`, then delegates to `giza_cli_main(argc, argv)`.

---

### 3. Build System

#### [MODIFY] `Makefile`

- Add `src/core/giza_query.c` to `CORE_SRCS`.
- Add `CLI_SRCS = src/cli.c` and `CLI_OBJS = $(patsubst src/%.c,$(B)/%.o,$(CLI_SRCS))`, link into `$(B)/tam-giza` (and `-include $(CLI_OBJS:.o=.d)`).
- Add `test_query` to `TEST_NAMES` so `$(B)/tests/test_query` builds and runs in both `make test` and `make sanitize`.
- Run `tests/test_cli.lua` in `_check` after `$(TEST_BINS)`:
  ```makefile
  @$(RUN_STAGE) "CLI tests" $(LUA) tests/test_cli.lua $(B)/tam-giza
  ```
  (Runs against `$(B)/sanitize/tam-giza` automatically during `make sanitize` too.)
- Keep `LUA ?= lua5.5` and all existing `TIMING` / `MAKE_TIMER` rules intact.

---

### 4. Tests

#### [NEW] `tests/test_query.c`

C17 unit tests covering:
1. `giza_task_is_open`, `giza_workspace_next_task_id` (monotonic sequence, skips archived IDs, handles different dates).
2. **Waiting reasons**: explicit `state: waiting` + `waiting_on`, `wait_until > today` (deferred), `wait_until == today` (no longer deferred), open blocker, multiple simultaneous reasons, broken `blocked_by` link.
3. **Blocking resolution**: task blocked by A and B stays blocked when A is done, unblocks when B is done or cancelled; `giza_find_unblocked_by` reports newly unblocked tasks accurately.
4. **Inbox, Today, Next views**: mutually consistent availability (`doing` appears in Today and Next unless blocked/deferred; overdue/due/scheduled appear in Today; future `scheduled` excluded from Today).
5. **Midnight / boundary dates**: `due`, `scheduled`, and `wait_until` flip cleanly from `2026-12-31` to `2027-01-01` (and leap day `2024-02-29`).
6. **Stale / aging**: threshold boundary (`age == stale_days` not stale, `age > stale_days` stale), `stale_days == 0` disables, future `updated_at` clamped to `0`.
7. **Search & filters**: case-insensitive match across title/body/tags/waiting_on/resume_note/project slug/name, project/tag/state filters, `include_closed`.
8. **Projects & WIP warnings**: per-project override (`-1` inherits workspace default, `0` disables, `> 0` overrides), `exceeded` advisory flag.
9. **Workspace check**: stray tmp, read-only higher format, cycle detection, broken blocker link, broken project link, open task in `archive/`.
10. **Deterministic ordering**: Today (`doing`, due, scheduled, priority, id) and Next (`doing`, priority, due, id) with no hidden urgency score.

#### [NEW] `tests/test_cli.lua`

Lua 5.5 (`#!/usr/bin/env lua5.5`) integration test suite running the compiled `tam-giza` binary against isolated temporary directories (always cleaned up on exit):
1. `--version`, `--help`, invalid option/subcommand exit code `2`.
2. `init` creates valid workspace; duplicate `init` fails cleanly.
3. **Capture**: `add "Buy shipping labels"` creates inbox task with generated `t-YYYYMMDD-NNNN` ID; second `add` increments sequence; verify file exists on disk.
4. **Clarify / refile**: add a project file, run `edit <id> --state next --project <slug> --tag ops --priority high --due 2027-01-05 --resume-note "..."`, verify it leaves `inbox` and appears in `next` and `show <id>` with project context.
5. **Date filters across midnight**: tasks with `scheduled: 2027-01-01`, `due: 2027-01-01`, `wait_until: 2027-01-01`; verify `list today --today 2026-12-31` vs `list today --today 2027-01-01` and `list waiting --today 2026-12-31` vs `--today 2027-01-01`.
6. **Blocking resolution**: add blocker A and dependent B (`--blocked-by A`); confirm B is in `waiting` with A's title and excluded from `today`/`next`; run `done A`; confirm output mentions B unblocked and B moves out of `waiting` into `today`/`next`.
7. **Cycle rejection**: `edit A --add-blocker B` when B depends on A exits `1` and leaves files unchanged.
8. **WIP advisory warning**: set `doing` above default limit 3; verify `add`/`edit`/`list` still exit `0` and emit advisory warning on stderr.
9. **Stale & Search & `--tsv`**: verify stale detection with `--stale-days`, case-insensitive search across body/resume_note/tags, and `--tsv` field counts.
10. **Workspace validation & `--clean-tmp`**: plant stray `tasks/t-x.md.tmp.999`, broken `blocked_by`, broken `project`, and read-only `format: 2` file; confirm `check` exits `1` and reports all of them; confirm `edit` on `format: 2` exits `4`; confirm `check --clean-tmp` deletes the stray tmp without touching real task files.
11. **Zero-data-loss round-trip**: hand-add an unknown header field `x_keep: value` and trailing body whitespace, run `edit` and `done`, verify both survive verbatim.

---

### 5. Milestone Documentation & Records

#### [MODIFY] `VERSION`
Bump `0.1.0` → `0.1.1`.

#### [MODIFY] `ROADMAP.md`
Mark `0.1.1` as `Done (2026-12-31)` and update current version line to `0.1.1` (next `0.1.2`).

#### [MODIFY] `plans/P02-core-and-tui.md`
Update status line (`0.1.0` and `0.1.1` done; next `0.1.2`).

#### [MODIFY] `README`
Update version note to reflect 0.1.1 CLI subcommands and query engine.

#### [MODIFY] `work/WHATNOW`
Update `STATE` and `NEXT` to point at `0.1.2` (`--tui` on `libtam-tui`, `keys/keybindings.md`, trial dataset).

#### [NEW] `work/W5-query-engine-and-cli`
Session record following `work/README-work` and `AI-BLAME.md` (no session IDs or transcript paths in the public repo).

#### [MODIFY] `tamlinux-private/blame/tam-giza.tsv`
Append `work/W5-query-engine-and-cli` row (commit locally, do not push `tamlinux-private`).

## Dependencies

- No new external dependencies. Uses C17 standard library, static `libtam` (`tam_time.h`, `tam_path_*`, `tam_str_*`, `tam_size_*`, `tam_reallocarray`), and Lua 5.5 for `tests/test_cli.lua`.

## Risks

- **Symlink/path traversal on `--clean-tmp`**: mitigated by validating every relative path with `tam_path_is_safe_rel`, joining with `tam_path_join_under`, checking `lstat` for a regular file, and only unlinking exact entries recorded in `ws->stray_tmps`.
- **Timezone ambiguity for aging**: mitigated by computing `age_days` from UTC civil date of `updated_at` vs `--today` (or local today) via `tam_rfc3339_parse` and `tam_date_diff_days`.
- **TSV escaping**: tabs and newlines inside free text (`title`, `resume_note`, reasons) are replaced with spaces in `--tsv` output so scripts can split strictly on `\t`.

## Acceptance / Verification Plan

### Automated Tests

Run inside `/home/fred/Code/tamlinux/tam-giza`:

```bash
make clean && make
make test
make sanitize
TIMING=0 make test
MAKE_TIMER= make test
lua5.5 /home/fred/Code/tamlinux/tam-idol/tools/check-lua55.lua .
/home/fred/Code/tamlinux/tam-idol/tools/idol-check .
/home/fred/Code/tamlinux/tam-idol/tools/idol-check --waits .
```

### Manual Verification

Smoke-test the CLI against a temporary copy of `playpen/sample-workspace` (never modifying the tracked sample directory):
```bash
tmp=$(mktemp -d)
cp -r playpen/sample-workspace "$tmp/ws"
./build/tam-giza -w "$tmp/ws" check
./build/tam-giza -w "$tmp/ws" list waiting --today 2026-12-31
./build/tam-giza -w "$tmp/ws" list today --today 2027-01-02
./build/tam-giza -w "$tmp/ws" show t-20261230-0001
rm -rf "$tmp"
```
Confirm exit codes, human readability, and that `tam-giza` produces zero compiler warnings.

Check `git status` and commit only claimed paths with proper AI trailers (`AI-Tool:`, `AI-Model:`, `Co-authored-by:`), pushing `dev` only in `tam-giza` (never pushing `tamlinux-private`).
