#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <tam.h>

#include "cli.h"
#include "giza_format.h"
#include "giza_gui.h"
#include "giza_model.h"
#include "giza_presenter.h"
#include "giza_query.h"
#include "giza_store.h"
#include "giza_tui.h"

#define EXIT_OK      0
#define EXIT_FAIL    1
#define EXIT_USAGE   2
#define EXIT_CONFLICT 3
#define EXIT_FORMAT  4

typedef struct {
    const char *workspace;
    const char *today;
    bool        help;
    bool        version;
} cli_globals_t;

static void print_usage(FILE *out) {
    fprintf(out,
        "tam-giza - project management for Tamlinux\n"
        "\n"
        "Usage:\n"
        "  tam-giza [global options] <command> [options]\n"
        "\n"
        "Global options:\n"
        "  -w, --workspace <dir>   workspace root (or $TAM_GIZA_DIR)\n"
        "      --today <YYYY-MM-DD> override today's civil date\n"
        "  -h, --help              show this help\n"
        "  -V, --version           print version\n"
        "\n"
        "Commands:\n"
        "  init                                create a new workspace\n"
        "  add [options] <title>               capture a task\n"
        "  list [view] [options]               view: inbox, today (default),\n"
        "                                      next, waiting, projects,\n"
        "                                      milestones, stale,\n"
        "                                      search <query>, all\n"
        "  show <id>                           show a task, project, milestone, or time entry\n"
        "  edit <id> [options]                 change a task\n"
        "  done <id> [--cancel]                complete (or cancel) a task;\n"
        "                                      a recurring task spawns its successor\n"
        "  milestone add|list|show|edit        manage milestones (0.3.0)\n"
        "  time start|stop|add|correct|list|export\n"
        "                                      track time; export for bookkeeping (0.3.1)\n"
        "  check [--clean-tmp]                 check workspace integrity\n"
        "  --tui                               text mode on libtam-tui\n"
        "  --gui                               window mode on tam-atom\n"
        "  --binds, --tui/--gui --binds        print the shared keys\n"
        "\n"
        "Run 'tam-giza <command> --help' for command options.\n");
}

static void print_subcommand_usage(FILE *out, const char *cmd) {
    if (strcmp(cmd, "add") == 0) {
        fprintf(out,
            "Usage: tam-giza add [options] <title>\n"
            "  --id <id> --state <state> --project <id|slug>\n"
            "  --priority <none|low|medium|high>\n"
            "  --scheduled <date> --due <date> --wait-until <date>\n"
            "  --waiting-on <text> --tag <tag> --blocked-by <id>\n"
            "  --milestone <id> --repeat <rule>\n"
            "  --resume-note <text> --visibility <private|client>\n"
            "  --billable --body <text> -- <title>\n");
    } else if (strcmp(cmd, "list") == 0) {
        fprintf(out,
            "Usage: tam-giza list [view] [options]\n"
            "  --project <id|slug> --milestone <id> --tag <tag>\n"
            "  --state <state> --stale-days <N> --include-closed --tsv\n");
    } else if (strcmp(cmd, "show") == 0) {
        fprintf(out, "Usage: tam-giza show <id>\n");
    } else if (strcmp(cmd, "edit") == 0) {
        fprintf(out,
            "Usage: tam-giza edit <id> [options]\n"
            "  --title <text> --state <state> --project <id|slug|none>\n"
            "  --priority <p> --scheduled <date|none> --due <date|none>\n"
            "  --wait-until <date|none> --waiting-on <text>\n"
            "  --resume-note <text> --add-tag <tag> --remove-tag <tag>\n"
            "  --add-blocker <id> --remove-blocker <id>\n"
            "  --visibility <private|client> --billable <true|false>\n"
            "  --milestone <id|none> --repeat <rule|none>\n"
            "  --body <text>\n");
    } else if (strcmp(cmd, "done") == 0) {
        fprintf(out, "Usage: tam-giza done <id> [--cancel]\n");
    } else if (strcmp(cmd, "check") == 0) {
        fprintf(out, "Usage: tam-giza check [--clean-tmp]\n");
    } else if (strcmp(cmd, "milestone") == 0) {
        fprintf(out,
            "Usage: tam-giza milestone <add|list|show|edit> [options]\n"
            "  add --project <id|slug> --name <text> [--id <id>]\n"
            "      [--baseline <date>] [--target <date>]\n"
            "      [--condition <text>] [--status <open|done|dropped>]\n"
            "  list [--tsv]\n"
            "  show <id>\n"
            "  edit <id> [--name <text>] [--project <id|slug|none>]\n"
            "      [--baseline <date|none>] [--target <date|none>]\n"
            "      [--condition <text>] [--status <open|done|dropped>]\n");
    } else if (strcmp(cmd, "time") == 0) {
        fprintf(out,
            "Usage: tam-giza time <start|stop|add|correct|list|export> [options]\n"
            "  start [--task <id>] [--project <id|slug>] [--billable]\n"
            "        [--note <text>] [--at <timestamp>]\n"
            "  stop [<entry-id>] [--at <timestamp>]\n"
            "  add --from <ts> --to <ts> [--task <id>] [--project <id|slug>]\n"
            "      [--billable] [--note <text>]\n"
            "  correct <entry-id> [--from <ts>] [--to <ts|none>]\n"
            "      [--task <id|none>] [--project <id|slug|none>]\n"
            "      [--billable <true|false>] [--note <text>]\n"
            "  list [--tsv] [--month <YYYY-MM>]\n"
            "  export --format <csv|json> --out <file>\n"
            "         [--from <date>] [--to <date>] [--at <timestamp>]\n");
    } else if (strcmp(cmd, "init") == 0) {
        fprintf(out, "Usage: tam-giza init\n");
    } else if (strcmp(cmd, "tui") == 0) {
        fprintf(out,
            "Usage: tam-giza --tui [--binds] [global options]\n"
            "  Text mode on libtam-tui; --binds prints its keys.\n");
    } else if (strcmp(cmd, "gui") == 0) {
        fprintf(out,
            "Usage: tam-giza --gui [--binds] [global options]\n"
            "  Window mode on tam-atom; --binds prints its keys.\n");
    } else {
        print_usage(out);
    }
}

static int err_exit(giza_err_t err, const char *what) {
    int code;
    if (err == GIZA_ERR_CONFLICT) {
        code = EXIT_CONFLICT;
    } else if (err == GIZA_ERR_UNSUPPORTED_FORMAT) {
        code = EXIT_FORMAT;
    } else {
        code = EXIT_FAIL;
    }
    fprintf(stderr, "tam-giza: %s: %s\n", what, giza_err_str(err));
    return code;
}

static bool is_global_value_opt(const char *arg) {
    return strcmp(arg, "-w") == 0 || strcmp(arg, "--workspace") == 0 ||
           strcmp(arg, "--today") == 0;
}

/* Extract global options from anywhere in argv, preserving the rest in order.
 * Stops global extraction after "--" so option-like title text is safe. */
static int split_globals(int argc, char **argv, cli_globals_t *g,
                         char ***out_argv, int *out_argc) {
    int n = 0;
    char **rest = calloc((size_t)(argc > 0 ? argc : 1), sizeof *rest);
    bool after_dd = false;

    if (rest == NULL) {
        return EXIT_FAIL;
    }
    rest[0] = argv[0];
    n = 1;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (!after_dd && strcmp(arg, "--") == 0) {
            after_dd = true;
            rest[n++] = argv[i];
            continue;
        }
        if (!after_dd && is_global_value_opt(arg)) {
            if (i + 1 >= argc) {
                fprintf(stderr, "tam-giza: %s needs a value\n", arg);
                free(rest);
                return EXIT_USAGE;
            }
            if (strcmp(arg, "--today") == 0) {
                g->today = argv[++i];
            } else {
                g->workspace = argv[++i];
            }
            continue;
        }
        if (!after_dd && (strcmp(arg, "-h") == 0 ||
                          strcmp(arg, "--help") == 0)) {
            g->help = true;
            continue;
        }
        if (!after_dd && (strcmp(arg, "-V") == 0 ||
                          strcmp(arg, "--version") == 0)) {
            g->version = true;
            continue;
        }
        rest[n++] = argv[i];
    }
    *out_argv = rest;
    *out_argc = n;
    return EXIT_OK;
}

static char *resolve_workspace(const cli_globals_t *g) {
    const char *xdg;
    const char *home;
    char *buf;

    if (g->workspace != NULL && g->workspace[0] != '\0') {
        return strdup(g->workspace);
    }
    const char *env = getenv("TAM_GIZA_DIR");
    if (env != NULL && env[0] != '\0') {
        return strdup(env);
    }
    xdg = getenv("XDG_DATA_HOME");
    if (xdg != NULL && xdg[0] != '\0' && xdg[0] == '/') {
        return tam_path_join(xdg, "tam-giza");
    }
    home = getenv("HOME");
    if (home == NULL || home[0] == '\0') {
        return NULL;
    }
    buf = tam_path_join(home, ".local");
    if (buf == NULL) {
        return NULL;
    }
    char *buf2 = tam_path_join(buf, "share");
    free(buf);
    if (buf2 == NULL) {
        return NULL;
    }
    char *buf3 = tam_path_join(buf2, "tam-giza");
    free(buf2);
    return buf3;
}

static int take_value(int argc, char **argv, size_t *i, const char *opt,
                      const char **val) {
    if (*i + 1 >= (size_t)argc) {
        fprintf(stderr, "tam-giza: %s needs a value\n", opt);
        return EXIT_USAGE;
    }
    *val = argv[++(*i)];
    return EXIT_OK;
}

static bool require_today(const cli_globals_t *g, char buf[11]) {
    if (g->today != NULL) {
        if (!giza_valid_date(g->today)) {
            fprintf(stderr, "tam-giza: invalid date '%s' (expected YYYY-MM-DD)\n",
                    g->today);
            return false;
        }
        memcpy(buf, g->today, 11);
        return true;
    }
    return giza_today_local(buf) == GIZA_OK;
}

static int load_workspace(const cli_globals_t *g, giza_workspace_t *ws,
                          char **out_path, char today[11]) {
    char *path = resolve_workspace(g);
    struct stat st;
    char *conf;
    giza_parse_err_t perr;
    giza_err_t err;

    if (path == NULL) {
        fprintf(stderr, "tam-giza: cannot resolve workspace path\n");
        return EXIT_FAIL;
    }
    conf = tam_path_join(path, "giza.conf");
    if (conf == NULL) {
        free(path);
        return EXIT_FAIL;
    }
    if (stat(conf, &st) != 0) {
        fprintf(stderr, "tam-giza: workspace not initialized at %s "
                        "(run 'tam-giza init')\n", path);
        free(conf);
        free(path);
        return EXIT_FAIL;
    }
    free(conf);
    giza_workspace_init(ws);
    memset(&perr, 0, sizeof perr);
    err = giza_workspace_load(path, ws, &perr);
    if (err != GIZA_OK) {
        if (perr.message[0] != '\0') {
            fprintf(stderr, "tam-giza: %s: %s (line %zu)\n", path,
                    perr.message, perr.line);
        }
        giza_workspace_free(ws);
        free(path);
        return err_exit(err, "load workspace");
    }
    if (!require_today(g, today)) {
        giza_workspace_free(ws);
        free(path);
        return EXIT_USAGE;
    }
    *out_path = path;
    return EXIT_OK;
}

static void warn_wip(const giza_workspace_t *ws,
                     const giza_project_t *project) {
    giza_wip_status_t overall = giza_query_wip(ws);

    if (overall.exceeded) {
        fprintf(stderr,
                "tam-giza: advisory: %zu doing tasks exceed WIP limit %d\n",
                overall.count, overall.limit);
    }
    if (project != NULL && project->wip_limit > 0) {
        size_t doing = 0;
        for (size_t i = 0; i < ws->tasks_len; i++) {
            if (ws->tasks[i].state == GIZA_TASK_DOING &&
                ws->tasks[i].project_id != NULL &&
                strcmp(ws->tasks[i].project_id, project->id) == 0) {
                doing++;
            }
        }
        if (doing > (size_t)project->wip_limit) {
            fprintf(stderr,
                    "tam-giza: advisory: project %s has %zu doing tasks "
                    "(WIP limit %d)\n",
                    project->slug, doing, project->wip_limit);
        }
    }
}

static char *join_words(int argc, char **argv, int start) {
    size_t total = 1;
    char *out;

    for (int i = start; i < argc; i++) {
        total += strlen(argv[i]) + (i > start ? 1u : 0u);
    }
    out = malloc(total);
    if (out == NULL) {
        return NULL;
    }
    out[0] = '\0';
    for (int i = start; i < argc; i++) {
        if (i > start) {
            strcat(out, " ");
        }
        strcat(out, argv[i]);
    }
    return out;
}

static char *tsv_sanitize(const char *s) {
    char *out;
    size_t len;

    if (s == NULL || s[0] == '\0') {
        return strdup("");
    }
    len = strlen(s);
    out = malloc(len + 1);
    if (out == NULL) {
        return NULL;
    }
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        out[i] = (c == '\t' || c == '\n' || c == '\r' || c == '\v' ||
                  c == '\f') ? ' ' : c;
    }
    out[len] = '\0';
    return out;
}

static bool parse_date_opt(const char *opt, const char *val) {
    if (val == NULL || (!giza_valid_date(val) &&
                        !(strcmp(val, "none") == 0))) {
        fprintf(stderr, "tam-giza: %s: invalid date '%s'\n", opt,
                val ? val : "");
        return false;
    }
    return true;
}

/* ------------------------------- init ---------------------------------- */

static int cmd_init(int argc, char **argv, const cli_globals_t *g) {
    char *path;
    giza_workspace_t ws;
    struct stat st;
    char *conf;
    giza_err_t err;

    (void)argc;
    (void)argv;
    path = resolve_workspace(g);
    if (path == NULL) {
        fprintf(stderr, "tam-giza: cannot resolve workspace path\n");
        return EXIT_FAIL;
    }
    conf = tam_path_join(path, "giza.conf");
    if (conf == NULL) {
        free(path);
        return EXIT_FAIL;
    }
    if (stat(conf, &st) == 0) {
        fprintf(stderr, "tam-giza: workspace already initialized at %s\n", path);
        free(conf);
        free(path);
        return EXIT_FAIL;
    }
    free(conf);
    giza_workspace_init(&ws);
    err = giza_workspace_create(path, &ws);
    giza_workspace_free(&ws);
    if (err != GIZA_OK) {
        int code = err_exit(err, "create workspace");
        free(path);
        return code;
    }
    printf("Initialized workspace %s\n", path);
    free(path);
    return EXIT_OK;
}

/* ------------------------------- add ----------------------------------- */

static int cmd_add(int argc, char **argv, const cli_globals_t *g) {
    giza_workspace_t ws;
    giza_task_t task;
    giza_query_filter_t filter;
    giza_query_result_t res;
    char *path = NULL;
    char today[11];
    char now[21];
    char idbuf[32];
    const char *title = NULL;
    const char *id_arg = NULL;
    const char *state_arg = NULL;
    const char *project_arg = NULL;
    const char *prio_arg = NULL;
    const char *scheduled = NULL;
    const char *due = NULL;
    const char *wait_until = NULL;
    const char *waiting_on = NULL;
    const char *resume_note = NULL;
    const char *vis_arg = NULL;
    const char *milestone_arg = NULL;
    const char *repeat_arg = NULL;
    const char *body = NULL;
    bool billable = false;
    bool after_dd = false;
    int arg_start = 1;
    giza_err_t err;
    int code = EXIT_OK;
    size_t i;

    if (argc > arg_start && strcmp(argv[arg_start], "--help") == 0) {
        print_subcommand_usage(stdout, "add");
        return EXIT_OK;
    }
    code = load_workspace(g, &ws, &path, today);
    if (code != EXIT_OK) {
        return code;
    }
    giza_task_init(&task);

    for (i = (size_t)arg_start; i < (size_t)argc; i++) {
        const char *arg = argv[i];
        const char *val;
        if (!after_dd && strcmp(arg, "--") == 0) {
            after_dd = true;
            continue;
        }
        if (after_dd || arg[0] != '-') {
            title = join_words(argc, argv, (int)i);
            if (title == NULL) {
                code = EXIT_FAIL;
                goto out;
            }
            break;
        }
        if (strcmp(arg, "--billable") == 0) {
            billable = true;
        } else if (strcmp(arg, "--id") == 0) {
            code = take_value(argc, argv, &i, arg, &id_arg);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--state") == 0) {
            code = take_value(argc, argv, &i, arg, &state_arg);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--project") == 0) {
            code = take_value(argc, argv, &i, arg, &project_arg);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--priority") == 0) {
            code = take_value(argc, argv, &i, arg, &prio_arg);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--scheduled") == 0) {
            code = take_value(argc, argv, &i, arg, &scheduled);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--due") == 0) {
            code = take_value(argc, argv, &i, arg, &due);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--wait-until") == 0) {
            code = take_value(argc, argv, &i, arg, &wait_until);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--waiting-on") == 0) {
            code = take_value(argc, argv, &i, arg, &waiting_on);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--resume-note") == 0) {
            code = take_value(argc, argv, &i, arg, &resume_note);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--visibility") == 0) {
            code = take_value(argc, argv, &i, arg, &vis_arg);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--milestone") == 0) {
            code = take_value(argc, argv, &i, arg, &milestone_arg);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--repeat") == 0) {
            code = take_value(argc, argv, &i, arg, &repeat_arg);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--body") == 0) {
            code = take_value(argc, argv, &i, arg, &body);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--tag") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            err = giza_str_list_push(&task.tags, val, strlen(val));
            if (err != GIZA_OK) { code = err_exit(err, "add tag"); goto out; }
        } else if (strcmp(arg, "--blocked-by") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            err = giza_str_list_push(&task.blocked_by, val, strlen(val));
            if (err != GIZA_OK) { code = err_exit(err, "add blocker"); goto out; }
        } else {
            fprintf(stderr, "tam-giza: unknown option '%s'\n", arg);
            code = EXIT_USAGE;
            goto out;
        }
    }
    if (title == NULL || title[0] == '\0') {
        fprintf(stderr, "tam-giza: add needs a title\n");
        code = EXIT_USAGE;
        goto out;
    }
    if (scheduled != NULL && !giza_valid_date(scheduled)) {
        fprintf(stderr, "tam-giza: --scheduled: invalid date '%s'\n", scheduled);
        code = EXIT_USAGE; goto out;
    }
    if (due != NULL && !giza_valid_date(due)) {
        fprintf(stderr, "tam-giza: --due: invalid date '%s'\n", due);
        code = EXIT_USAGE; goto out;
    }
    if (wait_until != NULL && !giza_valid_date(wait_until)) {
        fprintf(stderr, "tam-giza: --wait-until: invalid date '%s'\n", wait_until);
        code = EXIT_USAGE; goto out;
    }
    if (giza_now_utc(now) != GIZA_OK) {
        fprintf(stderr, "tam-giza: cannot read current time\n");
        code = EXIT_FAIL; goto out;
    }
    if (id_arg != NULL) {
        if (!giza_valid_id(id_arg)) {
            fprintf(stderr, "tam-giza: invalid task ID '%s'\n", id_arg);
            code = EXIT_USAGE; goto out;
        }
        snprintf(idbuf, sizeof idbuf, "%s", id_arg);
    } else {
        err = giza_workspace_next_task_id(&ws, today, idbuf);
        if (err != GIZA_OK) { code = err_exit(err, "generate task ID"); goto out; }
    }
    if (giza_workspace_find_task(&ws, idbuf) != NULL) {
        fprintf(stderr, "tam-giza: duplicate task ID '%s'\n", idbuf);
        code = EXIT_FAIL; goto out;
    }
    err = giza_set_str(&task.id, idbuf);
    if (err != GIZA_OK) { code = err_exit(err, "set id"); goto out; }
    err = giza_set_str(&task.title, title);
    if (err != GIZA_OK) { code = err_exit(err, "set title"); goto out; }
    task.state = GIZA_TASK_INBOX;
    if (state_arg != NULL) {
        if (!giza_task_state_from_str(state_arg, &task.state)) {
            fprintf(stderr, "tam-giza: invalid state '%s'\n", state_arg);
            code = EXIT_USAGE; goto out;
        }
    }
    if (project_arg != NULL) {
        const giza_project_t *p =
            giza_workspace_resolve_project_const(&ws, project_arg);
        if (p == NULL) {
            fprintf(stderr, "tam-giza: project '%s' not found\n", project_arg);
            code = EXIT_FAIL; goto out;
        }
        err = giza_set_str(&task.project_id, p->id);
        if (err != GIZA_OK) { code = err_exit(err, "set project"); goto out; }
    }
    if (milestone_arg != NULL) {
        const giza_milestone_t *ms =
            giza_workspace_find_milestone_const(&ws, milestone_arg);
        if (ms == NULL) {
            fprintf(stderr, "tam-giza: milestone '%s' not found\n", milestone_arg);
            code = EXIT_FAIL; goto out;
        }
        err = giza_set_str(&task.milestone_id, ms->id);
        if (err != GIZA_OK) { code = err_exit(err, "set milestone"); goto out; }
    }
    if (repeat_arg != NULL) {
        if (!giza_repeat_from_str(repeat_arg, &task.repeat)) {
            fprintf(stderr, "tam-giza: invalid repeat rule '%s' "
                            "(want e.g. 'fixed 1mo' or 'after-done 7d')\n",
                    repeat_arg);
            code = EXIT_USAGE; goto out;
        }
    }
    if (prio_arg != NULL) {
        if (!giza_priority_from_str(prio_arg, &task.priority)) {
            fprintf(stderr, "tam-giza: invalid priority '%s'\n", prio_arg);
            code = EXIT_USAGE; goto out;
        }
    }
    err = giza_set_str(&task.scheduled, scheduled);
    if (err == GIZA_OK) err = giza_set_str(&task.due, due);
    if (err == GIZA_OK) err = giza_set_str(&task.wait_until, wait_until);
    if (err == GIZA_OK) err = giza_set_str(&task.waiting_on, waiting_on);
    if (err == GIZA_OK) err = giza_set_str(&task.resume_note, resume_note);
    if (err == GIZA_OK) err = giza_set_str(&task.body, body);
    if (err != GIZA_OK) { code = err_exit(err, "set field"); goto out; }
    err = giza_task_refresh_repeat_anchor(&task);
    if (err != GIZA_OK) { code = err_exit(err, "set repeat_anchor"); goto out; }
    task.billable = billable;
    if (vis_arg != NULL) {
        if (!giza_visibility_from_str(vis_arg, &task.visibility)) {
            fprintf(stderr, "tam-giza: invalid visibility '%s'\n", vis_arg);
            code = EXIT_USAGE; goto out;
        }
    }
    for (i = 0; i < task.blocked_by.len; i++) {
        err = giza_task_add_blocked_by(&ws, &task, task.blocked_by.items[i]);
        if (err != GIZA_OK) {
            code = err_exit(err, "add blocked_by");
            goto out;
        }
    }
    err = giza_set_str(&task.created_at, now);
    if (err == GIZA_OK) err = giza_set_str(&task.updated_at, now);
    if (err != GIZA_OK) { code = err_exit(err, "set timestamp"); goto out; }
    if (task.state == GIZA_TASK_DONE || task.state == GIZA_TASK_CANCELLED) {
        err = giza_set_str(&task.completed_at, now);
        if (err != GIZA_OK) { code = err_exit(err, "set completed_at"); goto out; }
    }
    err = giza_workspace_add_task(&ws, &task, NULL);
    if (err != GIZA_OK) { code = err_exit(err, "add task"); goto out; }
    err = giza_save_task(&ws, giza_workspace_find_task(&ws, idbuf), false);
    if (err != GIZA_OK) { code = err_exit(err, "save task"); goto out; }

    printf("%s\n", idbuf);
    memset(&filter, 0, sizeof filter);
    filter.today = today;
    filter.stale_days = -1;
    filter.has_state = true;
    filter.state = GIZA_TASK_DOING;
    if (giza_query_tasks(&ws, GIZA_VIEW_ALL, &filter, &res) == GIZA_OK) {
        if (res.len > (size_t)ws.default_wip_limit &&
            ws.default_wip_limit > 0) {
            warn_wip(&ws, NULL);
        }
        giza_query_result_free(&res);
    }

out:
    giza_task_free(&task);
    free((void *)title);
    giza_workspace_free(&ws);
    free(path);
    return code;
}

/* ------------------------------- list ---------------------------------- */

static void print_wait_metadata(const giza_workspace_t *ws,
                                const giza_wait_info_t *wait) {
    if (wait->reasons & GIZA_WAIT_STATE) {
        printf(" state:waiting");
    }
    if (wait->reasons & GIZA_WAIT_DATE) {
        /* Date is printed from the task itself below. */
    }
    for (size_t j = 0; j < wait->open_blockers.len; j++) {
        const char *bid = wait->open_blockers.items[j];
        const giza_task_t *pred = giza_workspace_find_task_const(ws, bid);
        printf(" blocked_by:%s(%s)", bid,
               pred && pred->title ? pred->title : "(missing)");
    }
    for (size_t j = 0; j < wait->missing_blockers.len; j++) {
        printf(" blocked_by:%s(missing)", wait->missing_blockers.items[j]);
    }
}

static void print_task_human(const giza_workspace_t *ws,
                             const giza_task_row_t *row, size_t num) {
    const giza_task_t *t = row->task;

    printf("%zu  %-16s %-9s %-18s", num, t->id,
           giza_task_state_to_str(t->state),
           row->project ? row->project->slug : "-");
    printf("  [");
    if (t->due != NULL && t->due[0] != '\0') {
        printf(" due:%s%s", t->due, row->overdue ? "!" : "");
    }
    if (t->scheduled != NULL && t->scheduled[0] != '\0') {
        printf(" sched:%s", t->scheduled);
    }
    if (t->wait_until != NULL && t->wait_until[0] != '\0') {
        printf(" wait:%s", t->wait_until);
    }
    if (t->waiting_on != NULL && t->waiting_on[0] != '\0') {
        printf(" waiting_on:%s", t->waiting_on);
    }
    print_wait_metadata(ws, &row->wait);
    if (row->age_days >= 0) {
        printf(" age:%lldd", (long long)row->age_days);
    }
    if (row->stale) {
        printf(" stale");
    }
    if (t->resume_note != NULL && t->resume_note[0] != '\0') {
        printf(" resume:%s", t->resume_note);
    }
    if (t->milestone_id != NULL && t->milestone_id[0] != '\0') {
        printf(" milestone:%s", t->milestone_id);
    }
    if (t->repeat.mode != GIZA_REPEAT_NONE) {
        char rule[32];

        if (giza_repeat_to_str(&t->repeat, rule, sizeof(rule)) >= 0) {
            printf(" repeat:%s", rule);
        }
    }
    printf("]  %s\n", t->title ? t->title : "");
}

static void print_task_tsv(const giza_task_row_t *row, size_t num) {
    const giza_task_t *t = row->task;
    char *title = tsv_sanitize(t->title);
    char *reasons = tsv_sanitize(giza_wait_reasons_to_str(row->wait.reasons));

    printf("%zu\t%s\t%s\t%s\t%s\t%s\t%s\t%s\t%lld\t%s\t%s\n",
           num, t->id, giza_task_state_to_str(t->state),
           row->project ? row->project->slug : "",
           giza_priority_to_str(t->priority),
           t->scheduled ? t->scheduled : "",
           t->due ? t->due : "",
           t->wait_until ? t->wait_until : "",
           (long long)row->age_days,
           reasons ? reasons : "",
           title ? title : "");
    free(title);
    free(reasons);
}

static void print_project_human(const giza_project_row_t *row, size_t num) {
    const giza_project_t *p = row->project;
    printf("%zu  %-16s %-18s %-9s  open:%zu doing:%zu next:%zu "
           "waiting:%zu done:%zu stale:%zu wip:%d  %s\n",
           num, p->id, p->slug, giza_project_status_to_str(p->status),
           row->open_count, row->doing_count, row->next_count,
           row->waiting_count, row->done_count, row->stale_count,
           row->wip.limit, p->name ? p->name : "");
}

static void print_project_tsv(const giza_project_row_t *row, size_t num) {
    const giza_project_t *p = row->project;
    char *name = tsv_sanitize(p->name);
    printf("%zu\t%s\t%s\t%s\t%zu\t%zu\t%zu\t%zu\t%zu\t%zu\t%d\t%s\n",
           num, p->id, p->slug, giza_project_status_to_str(p->status),
           row->open_count, row->doing_count, row->next_count,
           row->waiting_count, row->done_count, row->stale_count,
           row->wip.limit, name ? name : "");
    free(name);
}

static void print_milestone_human(const giza_milestone_row_t *row, size_t num) {
    const giza_milestone_t *ms = row->milestone;
    char slip[32];

    if (row->has_slip) {
        snprintf(slip, sizeof slip, "%+lld", (long long)row->slip_days);
    } else {
        snprintf(slip, sizeof slip, "-");
    }
    printf("%zu  %-16s %-9s %-18s target:%s baseline:%s slip:%s "
           "open:%zu done:%zu cancelled:%zu growth:%zu%s  %s\n",
           num, ms->id, giza_milestone_status_to_str(ms->status),
           row->project ? row->project->slug : "-",
           ms->target_date ? ms->target_date : "-",
           ms->baseline_date ? ms->baseline_date : "-",
           slip, row->open_count, row->done_count, row->cancelled_count,
           row->growth_count, row->overdue ? " overdue" : "",
           ms->name ? ms->name : "");
}

static void print_milestone_tsv(const giza_milestone_row_t *row, size_t num) {
    const giza_milestone_t *ms = row->milestone;
    char *name = tsv_sanitize(ms->name);
    char slip[32];

    if (row->has_slip) {
        snprintf(slip, sizeof slip, "%lld", (long long)row->slip_days);
    } else {
        slip[0] = '\0';
    }
    printf("%zu\t%s\t%s\t%s\t%s\t%s\t%s\t%zu\t%zu\t%zu\t%zu\t%zu\t%s\t%s\n",
           num, ms->id, giza_milestone_status_to_str(ms->status),
           row->project ? row->project->slug : "",
           ms->target_date ? ms->target_date : "",
           ms->baseline_date ? ms->baseline_date : "",
           slip, row->total_count, row->open_count, row->done_count,
           row->cancelled_count, row->growth_count,
           row->overdue ? "true" : "false", name ? name : "");
    free(name);
}

static int cmd_list(int argc, char **argv, const cli_globals_t *g) {
    giza_workspace_t ws;
    char *path = NULL;
    char today[11];
    giza_query_filter_t filter;
    giza_query_result_t tasks;
    giza_project_list_t projects;
    giza_milestone_list_t milestones;
    giza_view_t view = GIZA_VIEW_TODAY;
    const char *search = NULL;
    const char *project_ref = NULL;
    const char *milestone_ref = NULL;
    const char *tag = NULL;
    const char *state_arg = NULL;
    const char *stale_arg = NULL;
    bool include_closed = false;
    bool tsv = false;
    bool projects_view = false;
    bool milestones_view = false;
    const char **words = NULL;
    size_t words_len = 0;
    int code = EXIT_OK;
    size_t i;

    if (argc > 1 && strcmp(argv[1], "--help") == 0) {
        print_subcommand_usage(stdout, "list");
        return EXIT_OK;
    }
    words = calloc((size_t)(argc > 0 ? argc : 1), sizeof *words);
    if (words == NULL) {
        return EXIT_FAIL;
    }
    memset(&filter, 0, sizeof filter);
    memset(&tasks, 0, sizeof tasks);
    memset(&projects, 0, sizeof projects);
    memset(&milestones, 0, sizeof milestones);
    code = load_workspace(g, &ws, &path, today);
    if (code != EXIT_OK) {
        goto out;
    }
    filter.today = today;
    filter.stale_days = -1;

    for (i = 1; i < (size_t)argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "--tsv") == 0) {
            tsv = true;
        } else if (strcmp(arg, "--include-closed") == 0) {
            include_closed = true;
        } else if (strcmp(arg, "--project") == 0) {
            code = take_value(argc, argv, &i, arg, &project_ref);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--milestone") == 0) {
            code = take_value(argc, argv, &i, arg, &milestone_ref);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--tag") == 0) {
            code = take_value(argc, argv, &i, arg, &tag);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--state") == 0) {
            code = take_value(argc, argv, &i, arg, &state_arg);
            if (code != EXIT_OK) goto out;
        } else if (strcmp(arg, "--stale-days") == 0) {
            code = take_value(argc, argv, &i, arg, &stale_arg);
            if (code != EXIT_OK) goto out;
            if (stale_arg == NULL || stale_arg[0] < '0' ||
                stale_arg[0] > '9') {
                fprintf(stderr, "tam-giza: --stale-days needs a non-negative integer\n");
                code = EXIT_USAGE; goto out;
            }
            filter.stale_days = atoi(stale_arg);
        } else if (arg[0] != '-') {
            words[words_len++] = arg;
        } else {
            fprintf(stderr, "tam-giza: unknown option '%s'\n", arg);
            code = EXIT_USAGE; goto out;
        }
    }
    if (words_len > 0) {
        if (strcmp(words[0], "projects") == 0) {
            projects_view = true;
        } else if (strcmp(words[0], "milestones") == 0) {
            milestones_view = true;
        } else if (!giza_view_from_str(words[0], &view)) {
            fprintf(stderr, "tam-giza: unknown view '%s'\n", words[0]);
            code = EXIT_USAGE; goto out;
        }
        if (view == GIZA_VIEW_SEARCH) {
            if (words_len < 2) {
                fprintf(stderr, "tam-giza: list search needs a query\n");
                code = EXIT_USAGE; goto out;
            }
            search = join_words((int)words_len, (char **)words, 1);
            if (search == NULL) { code = EXIT_FAIL; goto out; }
            filter.search = search;
        } else if (words_len > 1) {
            fprintf(stderr, "tam-giza: unexpected argument '%s'\n", words[1]);
            code = EXIT_USAGE; goto out;
        }
    }
    filter.project_ref = project_ref;
    filter.milestone_id = milestone_ref;
    filter.tag = tag;
    filter.include_closed = include_closed;
    if (state_arg != NULL) {
        if (!giza_task_state_from_str(state_arg, &filter.state)) {
            fprintf(stderr, "tam-giza: invalid state '%s'\n", state_arg);
            code = EXIT_USAGE; goto out;
        }
        filter.has_state = true;
    }

    if (milestones_view) {
        code = giza_query_milestones(&ws, today, &milestones);
        if (code != GIZA_OK) {
            code = err_exit(code, "query milestones");
            goto out;
        }
        for (size_t j = 0; j < milestones.len; j++) {
            if (tsv) print_milestone_tsv(&milestones.items[j], j + 1);
            else      print_milestone_human(&milestones.items[j], j + 1);
        }
        goto out;
    }
    if (projects_view) {
        code = giza_query_projects(&ws, today, filter.stale_days, &projects);
        if (code != GIZA_OK) {
            code = err_exit(code, "query projects");
            goto out;
        }
        for (size_t j = 0; j < projects.len; j++) {
            if (tsv) print_project_tsv(&projects.items[j], j + 1);
            else      print_project_human(&projects.items[j], j + 1);
        }
        for (size_t j = 0; j < projects.len; j++) {
            if (projects.items[j].wip.exceeded) {
                warn_wip(&ws, projects.items[j].project);
            }
        }
        warn_wip(&ws, NULL);
        goto out;
    }
    code = giza_query_tasks(&ws, view, &filter, &tasks);
    if (code != GIZA_OK) {
        code = err_exit(code, "query tasks");
        goto out;
    }
    for (size_t j = 0; j < tasks.len; j++) {
        if (tsv) print_task_tsv(&tasks.items[j], j + 1);
        else      print_task_human(&ws, &tasks.items[j], j + 1);
    }
    warn_wip(&ws, NULL);

out:
    free(words);
    free((void *)search);
    giza_query_result_free(&tasks);
    giza_project_list_free(&projects);
    giza_milestone_list_free(&milestones);
    giza_workspace_free(&ws);
    free(path);
    return code;
}

/* ----------------------------- milestone ------------------------------- */

static int cmd_milestone(int argc, char **argv, const cli_globals_t *g) {
    giza_workspace_t ws;
    char *path = NULL;
    char today[11];
    const char *action;
    int code = EXIT_OK;
    giza_err_t err;
    size_t i;

    if (argc < 2 || strcmp(argv[1], "--help") == 0) {
        print_subcommand_usage(stdout, "milestone");
        return argc < 2 ? EXIT_USAGE : EXIT_OK;
    }
    action = argv[1];
    if (strcmp(action, "add") != 0 && strcmp(action, "list") != 0 &&
        strcmp(action, "show") != 0 && strcmp(action, "edit") != 0) {
        fprintf(stderr, "tam-giza: unknown milestone action '%s' "
                        "(want add, list, show, or edit)\n", action);
        return EXIT_USAGE;
    }
    code = load_workspace(g, &ws, &path, today);
    if (code != EXIT_OK) {
        return code;
    }

    if (strcmp(action, "list") == 0) {
        giza_milestone_list_t milestones;
        bool tsv = false;

        memset(&milestones, 0, sizeof milestones);
        for (i = 2; i < (size_t)argc; i++) {
            if (strcmp(argv[i], "--tsv") == 0) {
                tsv = true;
            } else {
                fprintf(stderr, "tam-giza: unknown option '%s'\n", argv[i]);
                code = EXIT_USAGE;
                goto out;
            }
        }
        err = giza_query_milestones(&ws, today, &milestones);
        if (err != GIZA_OK) {
            code = err_exit(err, "query milestones");
            goto out;
        }
        for (i = 0; i < milestones.len; i++) {
            if (tsv) print_milestone_tsv(&milestones.items[i], i + 1);
            else      print_milestone_human(&milestones.items[i], i + 1);
        }
        giza_milestone_list_free(&milestones);
        goto out;
    }

    if (strcmp(action, "add") == 0) {
        giza_milestone_t ms;
        giza_milestone_t *added = NULL;
        const char *id_arg = NULL;
        const char *project_arg = NULL;
        const char *name_arg = NULL;
        const char *baseline = NULL;
        const char *target = NULL;
        const char *condition = NULL;
        const char *status_arg = NULL;
        const giza_project_t *proj = NULL;
        char idbuf[32];

        giza_milestone_init(&ms);
        for (i = 2; i < (size_t)argc; i++) {
            const char *arg = argv[i];
            if (strcmp(arg, "--id") == 0) {
                code = take_value(argc, argv, &i, arg, &id_arg);
            } else if (strcmp(arg, "--project") == 0) {
                code = take_value(argc, argv, &i, arg, &project_arg);
            } else if (strcmp(arg, "--name") == 0) {
                code = take_value(argc, argv, &i, arg, &name_arg);
            } else if (strcmp(arg, "--baseline") == 0) {
                code = take_value(argc, argv, &i, arg, &baseline);
            } else if (strcmp(arg, "--target") == 0) {
                code = take_value(argc, argv, &i, arg, &target);
            } else if (strcmp(arg, "--condition") == 0) {
                code = take_value(argc, argv, &i, arg, &condition);
            } else if (strcmp(arg, "--status") == 0) {
                code = take_value(argc, argv, &i, arg, &status_arg);
            } else {
                fprintf(stderr, "tam-giza: unknown option '%s'\n", arg);
                code = EXIT_USAGE;
                goto out;
            }
            if (code != EXIT_OK) goto out;
        }
        if (project_arg == NULL) {
            fprintf(stderr, "tam-giza: milestone add needs --project\n");
            code = EXIT_USAGE;
            goto out;
        }
        if (name_arg == NULL || name_arg[0] == '\0') {
            fprintf(stderr, "tam-giza: milestone add needs --name\n");
            code = EXIT_USAGE;
            goto out;
        }
        proj = giza_workspace_resolve_project_const(&ws, project_arg);
        if (proj == NULL) {
            fprintf(stderr, "tam-giza: project '%s' not found\n", project_arg);
            code = EXIT_FAIL;
            goto out;
        }
        if (baseline != NULL && !giza_valid_date(baseline)) {
            fprintf(stderr, "tam-giza: --baseline: invalid date '%s'\n", baseline);
            code = EXIT_USAGE;
            goto out;
        }
        if (target != NULL && !giza_valid_date(target)) {
            fprintf(stderr, "tam-giza: --target: invalid date '%s'\n", target);
            code = EXIT_USAGE;
            goto out;
        }
        if (status_arg != NULL &&
            !giza_milestone_status_from_str(status_arg, &ms.status)) {
            fprintf(stderr, "tam-giza: invalid status '%s'\n", status_arg);
            code = EXIT_USAGE;
            goto out;
        }
        if (id_arg != NULL) {
            if (!giza_valid_id(id_arg)) {
                fprintf(stderr, "tam-giza: invalid milestone ID '%s'\n", id_arg);
                code = EXIT_USAGE;
                goto out;
            }
            snprintf(idbuf, sizeof idbuf, "%s", id_arg);
        } else {
            err = giza_workspace_next_milestone_id(&ws, today, idbuf);
            if (err != GIZA_OK) {
                code = err_exit(err, "generate milestone ID");
                goto out;
            }
        }
        if (giza_workspace_find_milestone_const(&ws, idbuf) != NULL) {
            fprintf(stderr, "tam-giza: duplicate milestone ID '%s'\n", idbuf);
            code = EXIT_FAIL;
            goto out;
        }
        /* A new milestone's baseline is its first target. */
        if (baseline == NULL) {
            baseline = target;
        }
        err = giza_set_str(&ms.id, idbuf);
        if (err == GIZA_OK) err = giza_set_str(&ms.project_id, proj->id);
        if (err == GIZA_OK) err = giza_set_str(&ms.name, name_arg);
        if (err == GIZA_OK) err = giza_set_str(&ms.baseline_date, baseline);
        if (err == GIZA_OK) err = giza_set_str(&ms.target_date, target);
        if (err == GIZA_OK) err = giza_set_str(&ms.condition, condition);
        if (err != GIZA_OK) {
            code = err_exit(err, "set milestone field");
            giza_milestone_free(&ms);
            goto out;
        }
        ms.dirty = true;
        err = giza_workspace_add_milestone(&ws, &ms, &added);
        if (err != GIZA_OK) {
            code = err_exit(err, "add milestone");
            giza_milestone_free(&ms);
            goto out;
        }
        err = giza_save_milestone(&ws, added, false);
        if (err != GIZA_OK) {
            code = err_exit(err, "save milestone");
            goto out;
        }
        printf("%s\n", idbuf);
        goto out;
    }

    if (strcmp(action, "show") == 0) {
        giza_milestone_list_t milestones;
        const giza_milestone_t *ms;
        const giza_milestone_row_t *row = NULL;

        memset(&milestones, 0, sizeof milestones);
        if (argc < 3) {
            fprintf(stderr, "tam-giza: milestone show needs an ID\n");
            code = EXIT_USAGE;
            goto out;
        }
        ms = giza_workspace_find_milestone_const(&ws, argv[2]);
        if (ms == NULL) {
            fprintf(stderr, "tam-giza: milestone '%s' not found\n", argv[2]);
            code = EXIT_FAIL;
            goto out;
        }
        err = giza_query_milestones(&ws, today, &milestones);
        if (err != GIZA_OK) {
            code = err_exit(err, "query milestones");
            goto out;
        }
        for (i = 0; i < milestones.len; i++) {
            if (milestones.items[i].milestone == ms) {
                row = &milestones.items[i];
                break;
            }
        }
        printf("id: %s\n", ms->id);
        printf("name: %s\n", ms->name ? ms->name : "");
        printf("status: %s\n", giza_milestone_status_to_str(ms->status));
        printf("project: %s\n", row != NULL && row->project != NULL
               ? row->project->slug : "-");
        if (ms->baseline_date) printf("baseline_date: %s\n", ms->baseline_date);
        if (ms->target_date) printf("target_date: %s\n", ms->target_date);
        if (ms->condition) printf("condition: %s\n", ms->condition);
        printf("visibility: %s\n", giza_visibility_to_str(ms->visibility));
        if (row != NULL) {
            printf("total: %zu\n", row->total_count);
            printf("open: %zu\n", row->open_count);
            printf("done: %zu\n", row->done_count);
            printf("cancelled: %zu\n", row->cancelled_count);
            printf("baseline_scope: %zu\n", row->baseline_count);
            printf("scope_growth: %zu\n", row->growth_count);
            if (row->has_slip) {
                printf("slip_days: %lld\n", (long long)row->slip_days);
            }
            printf("overdue: %s\n", row->overdue ? "true" : "false");
        }
        for (i = 0; i < ms->unknown_fields.len; i++) {
            printf("x_%s: %s\n", ms->unknown_fields.items[i].key,
                   ms->unknown_fields.items[i].value);
        }
        if (ms->notes != NULL && ms->notes_len > 0) {
            printf("---\n");
            fwrite(ms->notes, 1, ms->notes_len, stdout);
            if (ms->notes[ms->notes_len - 1] != '\n') {
                printf("\n");
            }
        }
        giza_milestone_list_free(&milestones);
        goto out;
    }

    /* edit */
    {
        giza_milestone_t *ms;

        if (argc < 3) {
            fprintf(stderr, "tam-giza: milestone edit needs an ID\n");
            code = EXIT_USAGE;
            goto out;
        }
        ms = giza_workspace_find_milestone(&ws, argv[2]);
        if (ms == NULL) {
            fprintf(stderr, "tam-giza: milestone '%s' not found\n", argv[2]);
            code = EXIT_FAIL;
            goto out;
        }
        if (ms->read_only || ms->format_version > GIZA_FORMAT_VERSION) {
            fprintf(stderr, "tam-giza: milestone '%s' uses newer format %d; "
                            "upgrade tam-giza before editing\n",
                    argv[2], ms->format_version);
            code = EXIT_FORMAT;
            goto out;
        }
        for (i = 3; i < (size_t)argc; i++) {
            const char *arg = argv[i];
            const char *val;
            if (strcmp(arg, "--name") == 0) {
                code = take_value(argc, argv, &i, arg, &val);
                if (code != EXIT_OK) goto out;
                if (val[0] == '\0') {
                    fprintf(stderr, "tam-giza: --name needs text\n");
                    code = EXIT_USAGE;
                    goto out;
                }
                err = giza_set_str(&ms->name, val);
            } else if (strcmp(arg, "--project") == 0) {
                code = take_value(argc, argv, &i, arg, &val);
                if (code != EXIT_OK) goto out;
                if (strcmp(val, "none") == 0) {
                    err = giza_set_str(&ms->project_id, NULL);
                } else {
                    const giza_project_t *p =
                        giza_workspace_resolve_project_const(&ws, val);
                    if (p == NULL) {
                        fprintf(stderr, "tam-giza: project '%s' not found\n", val);
                        code = EXIT_FAIL;
                        goto out;
                    }
                    err = giza_set_str(&ms->project_id, p->id);
                }
            } else if (strcmp(arg, "--baseline") == 0 ||
                       strcmp(arg, "--target") == 0) {
                char **field = strcmp(arg, "--baseline") == 0
                    ? &ms->baseline_date : &ms->target_date;
                code = take_value(argc, argv, &i, arg, &val);
                if (code != EXIT_OK) goto out;
                if (!parse_date_opt(arg, val)) {
                    code = EXIT_USAGE;
                    goto out;
                }
                err = giza_set_str(field, strcmp(val, "none") == 0 ? NULL : val);
            } else if (strcmp(arg, "--condition") == 0) {
                code = take_value(argc, argv, &i, arg, &val);
                if (code != EXIT_OK) goto out;
                err = giza_set_str(&ms->condition,
                                   val[0] == '\0' ? NULL : val);
            } else if (strcmp(arg, "--status") == 0) {
                code = take_value(argc, argv, &i, arg, &val);
                if (code != EXIT_OK) goto out;
                if (!giza_milestone_status_from_str(val, &ms->status)) {
                    fprintf(stderr, "tam-giza: invalid status '%s'\n", val);
                    code = EXIT_USAGE;
                    goto out;
                }
                continue;
            } else {
                fprintf(stderr, "tam-giza: unknown option '%s'\n", arg);
                code = EXIT_USAGE;
                goto out;
            }
            if (err != GIZA_OK) {
                code = err_exit(err, "set milestone field");
                goto out;
            }
        }
        ms->dirty = true;
        err = giza_save_milestone(&ws, ms, false);
        if (err != GIZA_OK) {
            code = err_exit(err, "save milestone");
            goto out;
        }
        printf("%s updated\n", argv[2]);
        goto out;
    }

out:
    giza_workspace_free(&ws);
    free(path);
    return code;
}

/* ------------------------------- show ---------------------------------- */

/* ------------------------------- time -------------------------------- */

static void print_time_entry_show(const giza_time_entry_t *te,
                                  const char *now_utc) {
    char dur[32];
    int64_t secs = giza_time_entry_seconds(te, now_utc);

    printf("id: %s\n", te->id);
    printf("task: %s\n", te->task_id != NULL ? te->task_id : "-");
    printf("project: %s\n", te->project_id != NULL ? te->project_id : "-");
    printf("start: %s\n", te->start);
    printf("end: %s\n", te->end != NULL ? te->end : "(running)");
    printf("billable: %s\n", te->billable ? "true" : "false");
    printf("revision: %d\n", te->revision);
    printf("exported_at: %s\n",
           te->exported_at != NULL ? te->exported_at : "-");
    if (secs >= 0) {
        printf("duration_seconds: %lld\n", (long long)secs);
        giza_time_format_duration(secs, dur, sizeof dur);
        printf("duration: %s\n", dur);
    }
    printf("note: %s\n", te->note != NULL ? te->note : "");
}

static void print_time_entry_human(const giza_time_entry_t *te,
                                   const char *now_utc) {
    char dur[32];
    int64_t secs = giza_time_entry_seconds(te, now_utc);

    if (secs >= 0) {
        giza_time_format_duration(secs, dur, sizeof dur);
    } else {
        snprintf(dur, sizeof dur, "?");
    }
    printf("%s  %s..%s  %s  %s%s%s%s%s rev%d%s%s\n", te->id, te->start,
           te->end != NULL ? te->end : "running", dur,
           te->billable ? "billable" : "not-billable",
           te->task_id != NULL ? " task:" : "",
           te->task_id != NULL ? te->task_id : "",
           te->project_id != NULL ? " project:" : "",
           te->project_id != NULL ? te->project_id : "", te->revision,
           te->note != NULL && te->note[0] != '\0' ? " " : "",
           te->note != NULL ? te->note : "");
}

static void print_time_entry_tsv(const giza_time_entry_t *te,
                                 const char *now_utc) {
    char *note = tsv_sanitize(te->note);
    int64_t secs = giza_time_entry_seconds(te, now_utc);

    printf("%s\t%s\t%s\t%s\t%s\t%s\t%lld\t%d\t%s\t%s\n", te->id,
           te->task_id != NULL ? te->task_id : "",
           te->project_id != NULL ? te->project_id : "", te->start,
           te->end != NULL ? te->end : "",
           te->billable ? "true" : "false", (long long)secs, te->revision,
           te->exported_at != NULL ? te->exported_at : "",
           note != NULL ? note : "");
    free(note);
}

static int cmp_time_ptr(const void *a, const void *b) {
    const giza_time_entry_t *ea = *(const giza_time_entry_t *const *)a;
    const giza_time_entry_t *eb = *(const giza_time_entry_t *const *)b;
    int by_start = strcmp(ea->start, eb->start);

    return by_start != 0 ? by_start : strcmp(ea->id, eb->id);
}

/* Resolve a --task/--project option pair to stored IDs. On EXIT_OK,
 * the project out-param holds the resolved project ID (or NULL). */
static int resolve_time_refs(const giza_workspace_t *ws,
                             const char *task_id, const char *project_ref,
                             const char **out_project_id) {
    *out_project_id = NULL;
    if (task_id != NULL &&
        giza_workspace_find_task_const(ws, task_id) == NULL) {
        fprintf(stderr, "tam-giza: task '%s' not found\n", task_id);
        return EXIT_FAIL;
    }
    if (project_ref != NULL) {
        const giza_project_t *project =
            giza_workspace_resolve_project_const(ws, project_ref);

        if (project == NULL) {
            fprintf(stderr, "tam-giza: project '%s' not found\n",
                    project_ref);
            return EXIT_FAIL;
        }
        *out_project_id = project->id;
    }
    return EXIT_OK;
}

static int cmd_time(int argc, char **argv, const cli_globals_t *g) {
    giza_workspace_t ws;
    char *path = NULL;
    char today[11];
    const char *action;
    int code = EXIT_OK;
    giza_err_t err;
    char now[21];
    size_t i;

    if (argc < 2 || strcmp(argv[1], "--help") == 0) {
        print_subcommand_usage(stdout, "time");
        return argc < 2 ? EXIT_USAGE : EXIT_OK;
    }
    action = argv[1];
    if (strcmp(action, "start") != 0 && strcmp(action, "stop") != 0 &&
        strcmp(action, "add") != 0 && strcmp(action, "correct") != 0 &&
        strcmp(action, "list") != 0 && strcmp(action, "export") != 0) {
        fprintf(stderr, "tam-giza: unknown time action '%s' "
                        "(want start, stop, add, correct, list, or export)\n",
                action);
        return EXIT_USAGE;
    }
    code = load_workspace(g, &ws, &path, today);
    if (code != EXIT_OK) {
        return code;
    }
    if (giza_now_utc(now) != GIZA_OK) {
        fprintf(stderr, "tam-giza: cannot read current time\n");
        code = EXIT_FAIL;
        goto out;
    }

    if (strcmp(action, "start") == 0 || strcmp(action, "add") == 0) {
        const char *task_id = NULL;
        const char *project_ref = NULL;
        const char *project_id = NULL;
        const char *note = NULL;
        const char *at = NULL;
        const char *from_ts = NULL;
        const char *to_ts = NULL;
        bool billable = false;
        giza_time_entry_t *entry = NULL;
        char dur[32];

        for (i = 2; i < (size_t)argc; i++) {
            const char *arg = argv[i];

            if (strcmp(arg, "--task") == 0) {
                code = take_value(argc, argv, &i, arg, &task_id);
            } else if (strcmp(arg, "--project") == 0) {
                code = take_value(argc, argv, &i, arg, &project_ref);
            } else if (strcmp(arg, "--note") == 0) {
                code = take_value(argc, argv, &i, arg, &note);
            } else if (strcmp(arg, "--billable") == 0) {
                billable = true;
            } else if (strcmp(arg, "--at") == 0 && strcmp(action, "start") == 0) {
                code = take_value(argc, argv, &i, arg, &at);
            } else if (strcmp(arg, "--from") == 0 &&
                       strcmp(action, "add") == 0) {
                code = take_value(argc, argv, &i, arg, &from_ts);
            } else if (strcmp(arg, "--to") == 0 &&
                       strcmp(action, "add") == 0) {
                code = take_value(argc, argv, &i, arg, &to_ts);
            } else {
                fprintf(stderr, "tam-giza: unknown option '%s'\n", arg);
                code = EXIT_USAGE;
            }
            if (code != EXIT_OK) goto out;
        }
        code = resolve_time_refs(&ws, task_id, project_ref, &project_id);
        if (code != EXIT_OK) goto out;

        if (strcmp(action, "start") == 0) {
            const giza_time_entry_t *running =
                giza_time_running_const(&ws);

            if (at != NULL && !giza_valid_timestamp(at)) {
                fprintf(stderr, "tam-giza: --at: invalid timestamp '%s'\n", at);
                code = EXIT_USAGE;
                goto out;
            }
            if (running != NULL) {
                fprintf(stderr,
                        "tam-giza: timer already running: %s started %s "
                        "(stop it first)\n",
                        running->id, running->start);
                code = EXIT_FAIL;
                goto out;
            }
            err = giza_time_start(&ws, task_id, project_id,
                                  at != NULL ? at : now, billable, note,
                                  &entry);
            if (err != GIZA_OK) {
                code = err_exit(err, "start timer");
                goto out;
            }
            err = giza_save_time_entries(&ws);
            if (err != GIZA_OK) {
                code = err_exit(err, "save time entry");
                goto out;
            }
            printf("%s started %s\n", entry->id, entry->start);
        } else {
            if (from_ts == NULL || to_ts == NULL) {
                fprintf(stderr, "tam-giza: time add needs --from and --to\n");
                code = EXIT_USAGE;
                goto out;
            }
            if (!giza_valid_timestamp(from_ts) ||
                !giza_valid_timestamp(to_ts)) {
                fprintf(stderr, "tam-giza: invalid --from/--to timestamp\n");
                code = EXIT_USAGE;
                goto out;
            }
            err = giza_time_add(&ws, task_id, project_id, from_ts, to_ts,
                                billable, note, &entry);
            if (err != GIZA_OK) {
                code = err_exit(err, "add time entry");
                goto out;
            }
            err = giza_save_time_entries(&ws);
            if (err != GIZA_OK) {
                code = err_exit(err, "save time entry");
                goto out;
            }
            giza_time_format_duration(
                giza_time_entry_seconds(entry, NULL), dur, sizeof dur);
            printf("%s added %s..%s (%s)\n", entry->id, entry->start,
                   entry->end, dur);
        }
        goto out;
    }

    if (strcmp(action, "stop") == 0) {
        const char *entry_id = NULL;
        const char *at = NULL;
        giza_time_entry_t *entry = NULL;
        char dur[32];

        for (i = 2; i < (size_t)argc; i++) {
            if (strcmp(argv[i], "--at") == 0) {
                code = take_value(argc, argv, &i, "--at", &at);
                if (code != EXIT_OK) goto out;
            } else if (argv[i][0] != '-' && entry_id == NULL) {
                entry_id = argv[i];
            } else {
                fprintf(stderr, "tam-giza: unknown option '%s'\n", argv[i]);
                code = EXIT_USAGE;
                goto out;
            }
        }
        if (at != NULL && !giza_valid_timestamp(at)) {
            fprintf(stderr, "tam-giza: --at: invalid timestamp '%s'\n", at);
            code = EXIT_USAGE;
            goto out;
        }
        if (entry_id == NULL && giza_time_running_const(&ws) == NULL) {
            fprintf(stderr, "tam-giza: no timer running\n");
            code = EXIT_FAIL;
            goto out;
        }
        err = giza_time_stop(&ws, entry_id, at != NULL ? at : now, &entry);
        if (err != GIZA_OK) {
            code = err_exit(err, "stop timer");
            goto out;
        }
        err = giza_save_time_entries(&ws);
        if (err != GIZA_OK) {
            code = err_exit(err, "save time entry");
            goto out;
        }
        giza_time_format_duration(
            giza_time_entry_seconds(entry, NULL), dur, sizeof dur);
        printf("%s stopped %s (%s)\n", entry->id, entry->end, dur);
        goto out;
    }

    if (strcmp(action, "correct") == 0) {
        giza_time_correction_t corr;
        const char *entry_id = NULL;
        const char *task_arg = NULL;
        const char *project_arg = NULL;
        const giza_time_entry_t *entry;

        memset(&corr, 0, sizeof corr);
        corr.billable = -1;
        for (i = 2; i < (size_t)argc; i++) {
            const char *arg = argv[i];

            if (strcmp(arg, "--from") == 0) {
                code = take_value(argc, argv, &i, arg, &corr.start);
            } else if (strcmp(arg, "--to") == 0) {
                code = take_value(argc, argv, &i, arg, &corr.end);
            } else if (strcmp(arg, "--task") == 0) {
                code = take_value(argc, argv, &i, arg, &task_arg);
            } else if (strcmp(arg, "--project") == 0) {
                code = take_value(argc, argv, &i, arg, &project_arg);
            } else if (strcmp(arg, "--note") == 0) {
                code = take_value(argc, argv, &i, arg, &corr.note);
            } else if (strcmp(arg, "--billable") == 0) {
                const char *val = NULL;

                code = take_value(argc, argv, &i, arg, &val);
                if (code == EXIT_OK) {
                    if (strcmp(val, "true") == 0) {
                        corr.billable = 1;
                    } else if (strcmp(val, "false") == 0) {
                        corr.billable = 0;
                    } else {
                        fprintf(stderr,
                                "tam-giza: --billable expects true or false\n");
                        code = EXIT_USAGE;
                    }
                }
            } else if (arg[0] != '-' && entry_id == NULL) {
                entry_id = arg;
            } else {
                fprintf(stderr, "tam-giza: unknown option '%s'\n", arg);
                code = EXIT_USAGE;
            }
            if (code != EXIT_OK) goto out;
        }
        if (entry_id == NULL) {
            fprintf(stderr, "tam-giza: time correct needs an entry ID\n");
            code = EXIT_USAGE;
            goto out;
        }
        if (corr.start != NULL && !giza_valid_timestamp(corr.start)) {
            fprintf(stderr, "tam-giza: --from: invalid timestamp '%s'\n",
                    corr.start);
            code = EXIT_USAGE;
            goto out;
        }
        if (corr.end != NULL && strcmp(corr.end, "none") == 0) {
            corr.end = "";
        } else if (corr.end != NULL && !giza_valid_timestamp(corr.end)) {
            fprintf(stderr, "tam-giza: --to: invalid timestamp '%s'\n",
                    corr.end);
            code = EXIT_USAGE;
            goto out;
        }
        if (task_arg != NULL) {
            if (strcmp(task_arg, "none") == 0) {
                corr.task_id = "";
            } else if (giza_workspace_find_task_const(&ws, task_arg) ==
                       NULL) {
                fprintf(stderr, "tam-giza: task '%s' not found\n", task_arg);
                code = EXIT_FAIL;
                goto out;
            } else {
                corr.task_id = task_arg;
            }
        }
        if (project_arg != NULL) {
            if (strcmp(project_arg, "none") == 0) {
                corr.project_id = "";
            } else {
                const giza_project_t *project =
                    giza_workspace_resolve_project_const(&ws, project_arg);

                if (project == NULL) {
                    fprintf(stderr, "tam-giza: project '%s' not found\n",
                            project_arg);
                    code = EXIT_FAIL;
                    goto out;
                }
                corr.project_id = project->id;
            }
        }
        err = giza_time_correct(&ws, entry_id, &corr);
        if (err != GIZA_OK) {
            if (err == GIZA_ERR_NOT_FOUND) {
                fprintf(stderr, "tam-giza: no time entry with ID '%s'\n",
                        entry_id);
                code = EXIT_FAIL;
            } else {
                code = err_exit(err, "correct time entry");
            }
            goto out;
        }
        err = giza_save_time_entries(&ws);
        if (err != GIZA_OK) {
            code = err_exit(err, "save time entry");
            goto out;
        }
        entry = giza_workspace_find_time_entry_const(&ws, entry_id);
        printf("%s corrected revision %d\n", entry_id,
               entry != NULL ? entry->revision : 0);
        goto out;
    }

    if (strcmp(action, "list") == 0) {
        bool tsv = false;
        const char *month = NULL;
        const giza_time_entry_t **sorted = NULL;
        size_t sorted_len = 0;
        size_t pos = 0;

        for (i = 2; i < (size_t)argc; i++) {
            if (strcmp(argv[i], "--tsv") == 0) {
                tsv = true;
            } else if (strcmp(argv[i], "--month") == 0) {
                code = take_value(argc, argv, &i, "--month", &month);
                if (code != EXIT_OK) goto out;
            } else {
                fprintf(stderr, "tam-giza: unknown option '%s'\n", argv[i]);
                code = EXIT_USAGE;
                goto out;
            }
        }
        if (month != NULL && !giza_valid_time_month(month)) {
            fprintf(stderr, "tam-giza: invalid month '%s' (expected YYYY-MM)\n",
                    month);
            code = EXIT_USAGE;
            goto out;
        }
        if (ws.time_entries_len > 0) {
            sorted = malloc(ws.time_entries_len * sizeof *sorted);
            if (sorted == NULL) {
                code = err_exit(GIZA_ERR_NOMEM, "list time entries");
                goto out;
            }
        }
        for (i = 0; i < ws.time_entries_len; i++) {
            char entry_month[8];

            if (month != NULL &&
                (!giza_time_month_of(ws.time_entries[i].start,
                                     entry_month) ||
                 strcmp(entry_month, month) != 0)) {
                continue;
            }
            sorted[sorted_len++] = &ws.time_entries[i];
        }
        if (sorted_len > 1) {
            qsort(sorted, sorted_len, sizeof *sorted, cmp_time_ptr);
        }
        for (pos = 0; pos < sorted_len; pos++) {
            if (tsv) {
                print_time_entry_tsv(sorted[pos], now);
            } else {
                print_time_entry_human(sorted[pos], now);
            }
        }
        free(sorted);
        goto out;
    }

    if (strcmp(action, "export") == 0) {
        const char *format = NULL;
        const char *out_file = NULL;
        const char *from_date = NULL;
        const char *to_date = NULL;
        const char *at = NULL;
        const giza_time_entry_t **sel = NULL;
        size_t sel_len = 0;
        char *text_buf = NULL;
        int rc;

        for (i = 2; i < (size_t)argc; i++) {
            const char *arg = argv[i];

            if (strcmp(arg, "--format") == 0) {
                code = take_value(argc, argv, &i, arg, &format);
            } else if (strcmp(arg, "--out") == 0) {
                code = take_value(argc, argv, &i, arg, &out_file);
            } else if (strcmp(arg, "--from") == 0) {
                code = take_value(argc, argv, &i, arg, &from_date);
            } else if (strcmp(arg, "--to") == 0) {
                code = take_value(argc, argv, &i, arg, &to_date);
            } else if (strcmp(arg, "--at") == 0) {
                code = take_value(argc, argv, &i, arg, &at);
            } else {
                fprintf(stderr, "tam-giza: unknown option '%s'\n", arg);
                code = EXIT_USAGE;
            }
            if (code != EXIT_OK) goto out;
        }
        if (format == NULL || out_file == NULL) {
            fprintf(stderr,
                    "tam-giza: time export needs --format and --out\n");
            code = EXIT_USAGE;
            goto out;
        }
        if (strcmp(format, "csv") != 0 && strcmp(format, "json") != 0) {
            fprintf(stderr, "tam-giza: --format expects csv or json\n");
            code = EXIT_USAGE;
            goto out;
        }
        if (at != NULL && !giza_valid_timestamp(at)) {
            fprintf(stderr, "tam-giza: --at: invalid timestamp '%s'\n", at);
            code = EXIT_USAGE;
            goto out;
        }
        err = giza_time_export_select(&ws, from_date, to_date, &sel,
                                      &sel_len);
        if (err != GIZA_OK) {
            code = err_exit(err, "select entries to export");
            goto out;
        }
        if (strcmp(format, "csv") == 0) {
            err = giza_time_export_csv(sel, sel_len,
                                       at != NULL ? at : now, &text_buf);
        } else {
            err = giza_time_export_json(sel, sel_len,
                                        at != NULL ? at : now, &text_buf);
        }
        if (err != GIZA_OK) {
            giza_time_export_selection_free(sel);
            code = err_exit(err, "build export");
            goto out;
        }
        rc = tam_fs_write_atomic(out_file, text_buf, strlen(text_buf),
                                 TAM_FS_KEEP_MODE, 0644);
        free(text_buf);
        if (rc < 0) {
            giza_time_export_selection_free(sel);
            fprintf(stderr, "tam-giza: cannot write export '%s'\n", out_file);
            code = EXIT_FAIL;
            goto out;
        }
        /* Stamp receipts only now that the file holds them; a failed
         * save leaves the export re-runnable at the same revisions. */
        for (i = 0; i < sel_len; i++) {
            giza_time_entry_t *entry = (giza_time_entry_t *)sel[i];
            char month[8];

            err = giza_set_str(&entry->exported_at,
                               at != NULL ? at : now);
            if (err == GIZA_OK && giza_time_month_of(entry->start, month)) {
                err = giza_workspace_time_touch_month(&ws, month);
            }
            if (err != GIZA_OK) {
                giza_time_export_selection_free(sel);
                code = err_exit(err, "stamp export receipts");
                goto out;
            }
        }
        giza_time_export_selection_free(sel);
        err = giza_save_time_entries(&ws);
        if (err != GIZA_OK) {
            fprintf(stderr,
                    "tam-giza: export written to '%s' but receipts could "
                    "not be saved: %s\n",
                    out_file, giza_err_str(err));
            code = err_exit(err, "save export receipts");
            goto out;
        }
        printf("exported %zu entries to %s\n", sel_len, out_file);
        goto out;
    }

out:
    giza_workspace_free(&ws);
    free(path);
    return code;
}

static int cmd_show(int argc, char **argv, const cli_globals_t *g) {
    giza_workspace_t ws;
    char *path = NULL;
    char today[11];
    const char *id;
    giza_task_row_t row;
    giza_project_list_t projects;
    int code = EXIT_OK;
    giza_err_t err;

    if (argc > 1 && strcmp(argv[1], "--help") == 0) {
        print_subcommand_usage(stdout, "show");
        return EXIT_OK;
    }
    if (argc < 2) {
        fprintf(stderr, "tam-giza: show needs an ID\n");
        return EXIT_USAGE;
    }
    memset(&projects, 0, sizeof projects);
    id = argv[1];
    code = load_workspace(g, &ws, &path, today);
    if (code != EXIT_OK) {
        return code;
    }
    const giza_task_t *task = giza_workspace_find_task_const(&ws, id);
    if (task != NULL) {
        memset(&row, 0, sizeof row);
        err = giza_query_eval_task(&ws, task, today, -1, &row);
        if (err != GIZA_OK) {
            code = err_exit(err, "evaluate task");
            goto out;
        }
        printf("id: %s\n", task->id);
        printf("title: %s\n", task->title ? task->title : "");
        printf("state: %s%s\n", giza_task_state_to_str(task->state),
               giza_task_is_open(task) ? "" : " (closed)");
        printf("project: %s\n", row.project
               ? row.project->slug : "-");
        printf("priority: %s\n", giza_priority_to_str(task->priority));
        if (task->scheduled) printf("scheduled: %s\n", task->scheduled);
        if (task->due) {
            printf("due: %s%s%s\n", task->due,
                   row.overdue ? " (overdue)" : "",
                   row.due_today ? " (today)" : "");
        }
        if (task->wait_until) printf("wait_until: %s\n", task->wait_until);
        if (task->waiting_on) printf("waiting_on: %s\n", task->waiting_on);
        if (task->blocked_by.len > 0) {
            printf("blocked_by:");
            for (size_t j = 0; j < task->blocked_by.len; j++) {
                const char *bid = task->blocked_by.items[j];
                const giza_task_t *pred =
                    giza_workspace_find_task_const(&ws, bid);
                printf(" %s (%s)", bid,
                       pred ? (pred->title ? pred->title : "(no title)")
                            : "(missing)");
            }
            printf("\n");
        }
        if (task->tags.len > 0) {
            printf("tags:");
            for (size_t j = 0; j < task->tags.len; j++) {
                printf(" %s", task->tags.items[j]);
            }
            printf("\n");
        }
        if (task->milestone_id) {
            const giza_milestone_t *ms = giza_workspace_find_milestone_const(
                &ws, task->milestone_id);
            if (ms != NULL && ms->name != NULL) {
                printf("milestone: %s (%s)\n", task->milestone_id, ms->name);
            } else {
                printf("milestone: %s (missing)\n", task->milestone_id);
            }
        }
        if (task->repeat.mode != GIZA_REPEAT_NONE) {
            char rule[32];

            if (giza_repeat_to_str(&task->repeat, rule, sizeof(rule)) >= 0) {
                printf("repeat: %s\n", rule);
            }
        }
        if (task->resume_note) printf("resume_note: %s\n", task->resume_note);
        printf("visibility: %s\n", giza_visibility_to_str(task->visibility));
        printf("billable: %s\n", task->billable ? "true" : "false");
        printf("created_at: %s\n", task->created_at ? task->created_at : "");
        printf("updated_at: %s\n", task->updated_at ? task->updated_at : "");
        if (task->completed_at) printf("completed_at: %s\n", task->completed_at);
        if (row.age_days >= 0) printf("age_days: %lld\n", (long long)row.age_days);
        printf("stale: %s\n", row.stale ? "true" : "false");
        printf("availability: %s\n", row.wait.reasons == 0
               ? "available"
               : row.wait.reasons == GIZA_WAIT_STATE ? "waiting (state)"
               : "waiting");
        if (row.wait.reasons != 0) {
            printf("wait_reasons: %s\n",
                   giza_wait_reasons_to_str(row.wait.reasons));
            for (size_t j = 0; j < row.wait.open_blockers.len; j++) {
                const giza_task_t *pred = giza_workspace_find_task_const(
                    &ws, row.wait.open_blockers.items[j]);
                printf("  waiting_for: %s (%s)\n",
                       row.wait.open_blockers.items[j],
                       pred && pred->title ? pred->title : "(no title)");
            }
            for (size_t j = 0; j < row.wait.missing_blockers.len; j++) {
                printf("  waiting_for: %s (missing)\n",
                       row.wait.missing_blockers.items[j]);
            }
        }
        for (size_t j = 0; j < task->unknown_fields.len; j++) {
            printf("x_%s: %s\n", task->unknown_fields.items[j].key,
                   task->unknown_fields.items[j].value);
        }
        if (task->body != NULL && task->body_len > 0) {
            printf("---\n");
            fwrite(task->body, 1, task->body_len, stdout);
            if (task->body[task->body_len - 1] != '\n') {
                printf("\n");
            }
        }
        giza_task_row_free(&row);
    } else {
        const giza_project_t *p =
            giza_workspace_resolve_project_const(&ws, id);
        if (p == NULL) {
            const giza_milestone_t *ms =
                giza_workspace_find_milestone_const(&ws, id);
            if (ms == NULL) {
                const giza_time_entry_t *te =
                    giza_workspace_find_time_entry_const(&ws, id);
                if (te == NULL) {
                    fprintf(stderr,
                            "tam-giza: no task, project, milestone, or "
                            "time entry with ID '%s'\n", id);
                    code = EXIT_FAIL;
                    goto out;
                }
                {
                    char now_buf[21];

                    if (giza_now_utc(now_buf) != GIZA_OK) {
                        snprintf(now_buf, sizeof now_buf, "%s", te->start);
                    }
                    print_time_entry_show(te, now_buf);
                }
                goto out;
            }
            printf("id: %s\n", ms->id);
            printf("name: %s\n", ms->name ? ms->name : "");
            printf("status: %s\n", giza_milestone_status_to_str(ms->status));
            if (ms->project_id) printf("project: %s\n", ms->project_id);
            if (ms->baseline_date) printf("baseline_date: %s\n", ms->baseline_date);
            if (ms->target_date) printf("target_date: %s\n", ms->target_date);
            if (ms->condition) printf("condition: %s\n", ms->condition);
            printf("visibility: %s\n", giza_visibility_to_str(ms->visibility));
            for (size_t j = 0; j < ms->unknown_fields.len; j++) {
                printf("x_%s: %s\n", ms->unknown_fields.items[j].key,
                       ms->unknown_fields.items[j].value);
            }
            if (ms->notes != NULL && ms->notes_len > 0) {
                printf("---\n");
                fwrite(ms->notes, 1, ms->notes_len, stdout);
                if (ms->notes[ms->notes_len - 1] != '\n') {
                    printf("\n");
                }
            }
            goto out;
        }
        err = giza_query_projects(&ws, today, -1, &projects);
        if (err != GIZA_OK) {
            code = err_exit(err, "query projects");
            goto out;
        }
        printf("id: %s\n", p->id);
        printf("slug: %s\n", p->slug);
        printf("name: %s\n", p->name ? p->name : "");
        printf("status: %s\n", giza_project_status_to_str(p->status));
        if (p->client) printf("client: %s\n", p->client);
        printf("wip_limit: %d\n", p->wip_limit);
        printf("created_at: %s\n", p->created_at ? p->created_at : "");
        printf("updated_at: %s\n", p->updated_at ? p->updated_at : "");
        for (size_t j = 0; j < projects.len; j++) {
            if (strcmp(projects.items[j].project->id, p->id) == 0) {
                printf("open: %zu doing: %zu next: %zu waiting: %zu "
                       "done: %zu stale: %zu\n",
                       projects.items[j].open_count,
                       projects.items[j].doing_count,
                       projects.items[j].next_count,
                       projects.items[j].waiting_count,
                       projects.items[j].done_count,
                       projects.items[j].stale_count);
                break;
            }
        }
        for (size_t j = 0; j < p->unknown_fields.len; j++) {
            printf("x_%s: %s\n", p->unknown_fields.items[j].key,
                   p->unknown_fields.items[j].value);
        }
        if (p->notes != NULL && p->notes_len > 0) {
            printf("---\n");
            fwrite(p->notes, 1, p->notes_len, stdout);
            if (p->notes[p->notes_len - 1] != '\n') {
                printf("\n");
            }
        }
    }

out:
    giza_project_list_free(&projects);
    giza_workspace_free(&ws);
    free(path);
    return code;
}

/* ------------------------------- edit ---------------------------------- */

static int cmd_edit(int argc, char **argv, const cli_globals_t *g) {
    giza_workspace_t ws;
    char *path = NULL;
    char today[11];
    char now[21];
    const char *id;
    giza_task_t *task;
    giza_task_state_t new_state;
    bool state_changed = false;
    bool anchor_dirty = false;
    int code = EXIT_OK;
    giza_err_t err;
    size_t i;

    if (argc > 1 && strcmp(argv[1], "--help") == 0) {
        print_subcommand_usage(stdout, "edit");
        return EXIT_OK;
    }
    if (argc < 2) {
        fprintf(stderr, "tam-giza: edit needs an ID\n");
        return EXIT_USAGE;
    }
    id = argv[1];
    code = load_workspace(g, &ws, &path, today);
    if (code != EXIT_OK) {
        return code;
    }
    task = giza_workspace_find_task(&ws, id);
    if (task == NULL) {
        fprintf(stderr, "tam-giza: task '%s' not found\n", id);
        code = EXIT_FAIL;
        goto out;
    }
    if (task->read_only || task->format_version > GIZA_FORMAT_VERSION) {
        fprintf(stderr, "tam-giza: task '%s' uses newer format %d; "
                        "upgrade tam-giza before editing\n",
                id, task->format_version);
        code = EXIT_FORMAT;
        goto out;
    }

    for (i = 2; i < (size_t)argc; i++) {
        const char *arg = argv[i];
        const char *val;
        if (strcmp(arg, "--title") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            err = giza_set_str(&task->title, val);
            if (err != GIZA_OK) { code = err_exit(err, "set title"); goto out; }
        } else if (strcmp(arg, "--state") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            if (!giza_task_state_from_str(val, &new_state)) {
                fprintf(stderr, "tam-giza: invalid state '%s'\n", val);
                code = EXIT_USAGE; goto out;
            }
            state_changed = true;
        } else if (strcmp(arg, "--project") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            if (strcmp(val, "none") == 0) {
                err = giza_set_str(&task->project_id, NULL);
            } else {
                const giza_project_t *p =
                    giza_workspace_resolve_project_const(&ws, val);
                if (p == NULL) {
                    fprintf(stderr, "tam-giza: project '%s' not found\n", val);
                    code = EXIT_FAIL; goto out;
                }
                err = giza_set_str(&task->project_id, p->id);
            }
            if (err != GIZA_OK) { code = err_exit(err, "set project"); goto out; }
        } else if (strcmp(arg, "--priority") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            if (!giza_priority_from_str(val, &task->priority)) {
                fprintf(stderr, "tam-giza: invalid priority '%s'\n", val);
                code = EXIT_USAGE; goto out;
            }
        } else if (strcmp(arg, "--scheduled") == 0 ||
                   strcmp(arg, "--due") == 0 ||
                   strcmp(arg, "--wait-until") == 0) {
            char **field = strcmp(arg, "--scheduled") == 0
                ? &task->scheduled
                : (strcmp(arg, "--due") == 0 ? &task->due : &task->wait_until);
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            if (!parse_date_opt(arg, val)) { code = EXIT_USAGE; goto out; }
            err = giza_set_str(field, strcmp(val, "none") == 0 ? NULL : val);
            if (err != GIZA_OK) { code = err_exit(err, "set date"); goto out; }
            if (field == &task->scheduled || field == &task->due)
                anchor_dirty = true;
        } else if (strcmp(arg, "--waiting-on") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            err = giza_set_str(&task->waiting_on,
                               val[0] == '\0' ? NULL : val);
            if (err != GIZA_OK) { code = err_exit(err, "set waiting_on"); goto out; }
        } else if (strcmp(arg, "--resume-note") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            err = giza_set_str(&task->resume_note,
                               val[0] == '\0' ? NULL : val);
            if (err != GIZA_OK) { code = err_exit(err, "set resume_note"); goto out; }
        } else if (strcmp(arg, "--add-tag") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            err = giza_str_list_push(&task->tags, val, strlen(val));
            if (err != GIZA_OK) { code = err_exit(err, "add tag"); goto out; }
        } else if (strcmp(arg, "--remove-tag") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            (void)giza_str_list_remove(&task->tags, val);
        } else if (strcmp(arg, "--add-blocker") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            err = giza_task_add_blocked_by(&ws, task, val);
            if (err != GIZA_OK) { code = err_exit(err, "add blocker"); goto out; }
        } else if (strcmp(arg, "--remove-blocker") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            (void)giza_str_list_remove(&task->blocked_by, val);
        } else if (strcmp(arg, "--visibility") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            if (!giza_visibility_from_str(val, &task->visibility)) {
                fprintf(stderr, "tam-giza: invalid visibility '%s'\n", val);
                code = EXIT_USAGE; goto out;
            }
        } else if (strcmp(arg, "--billable") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            if (strcmp(val, "true") == 0) task->billable = true;
            else if (strcmp(val, "false") == 0) task->billable = false;
            else {
                fprintf(stderr, "tam-giza: --billable expects true or false\n");
                code = EXIT_USAGE; goto out;
            }
        } else if (strcmp(arg, "--milestone") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            if (strcmp(val, "none") == 0) {
                err = giza_set_str(&task->milestone_id, NULL);
            } else {
                const giza_milestone_t *ms =
                    giza_workspace_find_milestone_const(&ws, val);
                if (ms == NULL) {
                    fprintf(stderr, "tam-giza: milestone '%s' not found\n", val);
                    code = EXIT_FAIL; goto out;
                }
                err = giza_set_str(&task->milestone_id, ms->id);
            }
            if (err != GIZA_OK) { code = err_exit(err, "set milestone"); goto out; }
        } else if (strcmp(arg, "--repeat") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            if (strcmp(val, "none") == 0) {
                memset(&task->repeat, 0, sizeof task->repeat);
            } else if (!giza_repeat_from_str(val, &task->repeat)) {
                fprintf(stderr, "tam-giza: invalid repeat rule '%s'\n", val);
                code = EXIT_USAGE; goto out;
            }
            anchor_dirty = true;
        } else if (strcmp(arg, "--body") == 0) {
            code = take_value(argc, argv, &i, arg, &val);
            if (code != EXIT_OK) goto out;
            err = giza_set_str(&task->body, val);
            if (err != GIZA_OK) { code = err_exit(err, "set body"); goto out; }
        } else {
            fprintf(stderr, "tam-giza: unknown option '%s'\n", arg);
            code = EXIT_USAGE;
            goto out;
        }
    }
    if (anchor_dirty) {
        err = giza_task_refresh_repeat_anchor(task);
        if (err != GIZA_OK) { code = err_exit(err, "set repeat_anchor"); goto out; }
    }
    if (giza_now_utc(now) != GIZA_OK) {
        fprintf(stderr, "tam-giza: cannot read current time\n");
        code = EXIT_FAIL; goto out;
    }
    {
        char successor_id[32] = "";

        if (state_changed && new_state == GIZA_TASK_DONE) {
            err = giza_task_complete_with_recurrence(&ws, task, now, today,
                                                     successor_id);
            if (err == GIZA_OK) {
                /* Spawning may have reallocated ws->tasks. */
                task = giza_workspace_find_task(&ws, id);
                if (task == NULL) {
                    err = GIZA_ERR_NOT_FOUND;
                }
            }
        } else if (state_changed) {
            err = giza_task_set_state(task, new_state, now);
        } else {
            err = giza_set_str(&task->updated_at, now);
        }
        if (err != GIZA_OK) { code = err_exit(err, "update task"); goto out; }
        /* Successor first: if its save fails the original stays open
         * on disk and a retry completes cleanly (B2). */
        if (successor_id[0] != '\0') {
            giza_task_t *succ = giza_workspace_find_task(&ws, successor_id);
            if (succ == NULL) {
                code = err_exit(GIZA_ERR_NOT_FOUND, "save successor task");
                goto out;
            }
            err = giza_save_task(&ws, succ, false);
            if (err != GIZA_OK) {
                code = err_exit(err, "save successor task");
                goto out;
            }
        }
        task->dirty = true;
        err = giza_save_task(&ws, task, false);
        if (err != GIZA_OK) { code = err_exit(err, "save task"); goto out; }
        if (successor_id[0] != '\0') {
            printf("%s updated\nsuccessor: %s\n", id, successor_id);
        } else {
            printf("%s updated\n", id);
        }
    }
    warn_wip(&ws, task->project_id
             ? giza_workspace_resolve_project_const(&ws, task->project_id)
             : NULL);

out:
    giza_workspace_free(&ws);
    free(path);
    return code;
}

/* ------------------------------- done ---------------------------------- */

static int cmd_done(int argc, char **argv, const cli_globals_t *g) {
    giza_workspace_t ws;
    char *path = NULL;
    char today[11];
    char now[21];
    const char *id;
    giza_task_t *task;
    giza_str_list_t unblocked;
    giza_err_t err;
    int code = EXIT_OK;
    bool cancel = false;

    if (argc > 1 && strcmp(argv[1], "--help") == 0) {
        print_subcommand_usage(stdout, "done");
        return EXIT_OK;
    }
    if (argc < 2) {
        fprintf(stderr, "tam-giza: done needs an ID\n");
        return EXIT_USAGE;
    }
    id = argv[1];
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--cancel") == 0) {
            cancel = true;
        } else {
            fprintf(stderr, "tam-giza: unknown option '%s'\n", argv[i]);
            return EXIT_USAGE;
        }
    }
    code = load_workspace(g, &ws, &path, today);
    if (code != EXIT_OK) {
        return code;
    }
    task = giza_workspace_find_task(&ws, id);
    if (task == NULL) {
        fprintf(stderr, "tam-giza: task '%s' not found\n", id);
        code = EXIT_FAIL;
        goto out;
    }
    if (task->read_only || task->format_version > GIZA_FORMAT_VERSION) {
        fprintf(stderr, "tam-giza: task '%s' uses newer format %d; "
                        "upgrade tam-giza before editing\n",
                id, task->format_version);
        code = EXIT_FORMAT;
        goto out;
    }
    if (giza_now_utc(now) != GIZA_OK) {
        fprintf(stderr, "tam-giza: cannot read current time\n");
        code = EXIT_FAIL; goto out;
    }
    memset(&unblocked, 0, sizeof unblocked);
    err = giza_find_unblocked_by(&ws, id, today, &unblocked);
    if (err != GIZA_OK) {
        code = err_exit(err, "check dependents");
        goto out;
    }
    {
        char successor_id[32] = "";

        if (cancel) {
            err = giza_task_set_state(task, GIZA_TASK_CANCELLED, now);
        } else {
            err = giza_task_complete_with_recurrence(&ws, task, now, today,
                                                     successor_id);
            if (err == GIZA_OK) {
                /* Spawning may have reallocated ws->tasks. */
                task = giza_workspace_find_task(&ws, id);
                if (task == NULL) {
                    err = GIZA_ERR_NOT_FOUND;
                }
            }
        }
        if (err != GIZA_OK) { code = err_exit(err, "transition task"); goto out; }
        /* Successor first (B2): a failed successor save leaves the
         * original untouched on disk, ready for a clean retry. */
        if (successor_id[0] != '\0') {
            giza_task_t *succ = giza_workspace_find_task(&ws, successor_id);
            if (succ == NULL) {
                code = err_exit(GIZA_ERR_NOT_FOUND, "save successor task");
                goto out;
            }
            err = giza_save_task(&ws, succ, false);
            if (err != GIZA_OK) {
                code = err_exit(err, "save successor task");
                goto out;
            }
        }
        task->dirty = true;
        err = giza_save_task(&ws, task, false);
        if (err != GIZA_OK) { code = err_exit(err, "save task"); goto out; }
        printf("%s -> %s\n", id, cancel ? "cancelled" : "done");
        if (successor_id[0] != '\0') {
            printf("successor: %s\n", successor_id);
        }
    }
    for (size_t i = 0; i < unblocked.len; i++) {
        printf("%s -> unblocked\n", unblocked.items[i]);
    }
    giza_str_list_free(&unblocked);

out:
    giza_workspace_free(&ws);
    free(path);
    return code;
}

/* ------------------------------- check --------------------------------- */

static void print_check_report(const giza_check_report_t *report) {
    for (size_t i = 0; i < report->issues_len; i++) {
        const giza_check_issue_t *issue = &report->issues[i];
        printf("%s: %s: %s\n", giza_issue_kind_to_str(issue->kind),
               issue->subject, issue->detail);
    }
    if (report->overall_wip.exceeded) {
        fprintf(stderr,
                "tam-giza: advisory: %zu doing tasks exceed WIP limit %d\n",
                report->overall_wip.count, report->overall_wip.limit);
    }
    for (size_t i = 0; i < report->projects.len; i++) {
        const giza_project_row_t *row = &report->projects.items[i];
        if (row->wip.exceeded) {
            fprintf(stderr,
                    "tam-giza: advisory: project %s has %zu doing tasks "
                    "(WIP limit %d)\n",
                    row->project->slug, row->wip.count, row->wip.limit);
        }
    }
}

static int cmd_check(int argc, char **argv, const cli_globals_t *g) {
    giza_workspace_t ws;
    char *path = NULL;
    char today[11];
    giza_check_report_t report;
    bool clean_tmp = false;
    size_t removed = 0;
    int code = EXIT_OK;
    giza_err_t err;

    if (argc > 1 && strcmp(argv[1], "--help") == 0) {
        print_subcommand_usage(stdout, "check");
        return EXIT_OK;
    }
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--clean-tmp") == 0) {
            clean_tmp = true;
        } else {
            fprintf(stderr, "tam-giza: unknown option '%s'\n", argv[i]);
            return EXIT_USAGE;
        }
    }
    code = load_workspace(g, &ws, &path, today);
    if (code != EXIT_OK) {
        return code;
    }
    if (clean_tmp) {
        for (size_t i = 0; i < ws.stray_tmps.len; i++) {
            const char *rel = ws.stray_tmps.items[i];
            char *full = NULL;
            struct stat st;
            if (tam_path_is_safe_rel(rel)) {
                full = tam_path_join_under(path, rel);
            }
            if (full == NULL || lstat(full, &st) != 0 || !S_ISREG(st.st_mode)) {
                fprintf(stderr, "tam-giza: refusing to clean unsafe temp '%s'\n",
                        rel);
                free(full);
                code = EXIT_FAIL;
                goto out;
            }
            if (unlink(full) != 0) {
                fprintf(stderr, "tam-giza: cannot remove '%s'\n", rel);
                free(full);
                code = EXIT_FAIL;
                goto out;
            }
            printf("Removed stray temp file %s\n", rel);
            free(full);
            removed++;
        }
        if (removed > 0) {
            giza_workspace_free(&ws);
            giza_workspace_init(&ws);
            err = giza_workspace_load(path, &ws, NULL);
            if (err != GIZA_OK) {
                code = err_exit(err, "reload workspace");
                goto out;
            }
        }
    }
    memset(&report, 0, sizeof report);
    err = giza_workspace_check(&ws, today, &report);
    if (err != GIZA_OK) {
        code = err_exit(err, "check workspace");
        goto out;
    }
    print_check_report(&report);
    if (report.issues_len == 0) {
        printf("Workspace OK\n");
    } else {
        code = EXIT_FAIL;
    }
    giza_check_report_free(&report);

out:
    giza_workspace_free(&ws);
    free(path);
    return code;
}

int giza_cli_main(int argc, char **argv) {
    cli_globals_t g;
    char **rest = NULL;
    int rest_argc = 0;
    int code;

    memset(&g, 0, sizeof g);
    code = split_globals(argc, argv, &g, &rest, &rest_argc);
    if (code != EXIT_OK) {
        return code;
    }
    if (g.version) {
        printf("tam-giza %s\n", TAM_GIZA_VERSION);
        code = EXIT_OK;
        goto out;
    }
    if (g.today != NULL && !giza_valid_date(g.today)) {
        fprintf(stderr, "tam-giza: invalid date '%s' (expected YYYY-MM-DD)\n",
                g.today);
        code = EXIT_USAGE;
        goto out;
    }
    if (rest_argc >= 2 && strcmp(rest[1], "--tui") == 0) {
        if (g.help) {
            print_subcommand_usage(stdout, "tui");
            code = EXIT_OK;
        } else if (rest_argc == 3 && strcmp(rest[2], "--binds") == 0) {
            code = giza_ui_print_binds(stdout);
        } else if (rest_argc != 2) {
            fprintf(stderr, "tam-giza: --tui takes no arguments "
                            "(only --binds)\n");
            code = EXIT_USAGE;
        } else {
            char *path = resolve_workspace(&g);
            char today[11];
            if (path == NULL) {
                fprintf(stderr, "tam-giza: cannot resolve workspace path\n");
                code = EXIT_FAIL;
            } else if (!require_today(&g, today)) {
                code = EXIT_USAGE;
            } else {
                code = giza_tui_main(path, today);
            }
            free(path);
        }
        goto out;
    }
    if (rest_argc >= 2 && strcmp(rest[1], "--gui") == 0) {
        if (g.help) {
            print_subcommand_usage(stdout, "gui");
            code = EXIT_OK;
        } else if (rest_argc == 3 && strcmp(rest[2], "--binds") == 0) {
            code = giza_ui_print_binds(stdout);
        } else if (rest_argc != 2) {
            fprintf(stderr, "tam-giza: --gui takes no arguments "
                            "(only --binds)\n");
            code = EXIT_USAGE;
        } else {
            char *path = resolve_workspace(&g);
            char today[11];
            if (path == NULL) {
                fprintf(stderr, "tam-giza: cannot resolve workspace path\n");
                code = EXIT_FAIL;
            } else if (!require_today(&g, today)) {
                code = EXIT_USAGE;
            } else {
                code = giza_gui_main(path, today);
            }
            free(path);
        }
        goto out;
    }
    if (rest_argc >= 2 && strcmp(rest[1], "--binds") == 0) {
        if (rest_argc != 2) {
            fprintf(stderr, "tam-giza: --binds takes no arguments\n");
            code = EXIT_USAGE;
        } else {
            code = giza_ui_print_binds(stdout);
        }
        goto out;
    }
    if (g.help || rest_argc < 2) {
        print_usage(stdout);
        code = EXIT_OK;
        goto out;
    }
    if (rest[1] == NULL) {
        code = EXIT_USAGE;
        goto out;
    }
    const char *cmd = rest[1];
    /* Handlers take argv[1] as their first argument, so drop the command. */
    char **sub = calloc((size_t)rest_argc, sizeof *sub);
    if (sub == NULL) {
        code = EXIT_FAIL;
        goto out;
    }
    sub[0] = rest[0];
    for (int i = 2; i < rest_argc; i++) {
        sub[i - 1] = rest[i];
    }
    int sub_argc = rest_argc - 1;

    if (strcmp(cmd, "init") == 0) {
        code = cmd_init(sub_argc, sub, &g);
    } else if (strcmp(cmd, "add") == 0) {
        code = cmd_add(sub_argc, sub, &g);
    } else if (strcmp(cmd, "list") == 0) {
        code = cmd_list(sub_argc, sub, &g);
    } else if (strcmp(cmd, "show") == 0) {
        code = cmd_show(sub_argc, sub, &g);
    } else if (strcmp(cmd, "edit") == 0) {
        code = cmd_edit(sub_argc, sub, &g);
    } else if (strcmp(cmd, "done") == 0) {
        code = cmd_done(sub_argc, sub, &g);
    } else if (strcmp(cmd, "milestone") == 0) {
        code = cmd_milestone(sub_argc, sub, &g);
    } else if (strcmp(cmd, "time") == 0) {
        code = cmd_time(sub_argc, sub, &g);
    } else if (strcmp(cmd, "check") == 0) {
        code = cmd_check(sub_argc, sub, &g);
    } else {
        fprintf(stderr, "tam-giza: unknown command '%s' (try --help)\n", cmd);
        code = EXIT_USAGE;
    }
    free(sub);

out:
    free(rest);
    return code;
}
