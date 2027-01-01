/* Text mode (--tui) for tam-giza: libtam-tui front end over the
 * 0.1.0 core and the 0.1.1 query engine (plans/P02-core-and-tui.md,
 * plans/P06-tui.md). Views are tabs; every mutation saves one task
 * atomically through the store, which detects external edits. */

#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <tam.h>

#include "giza_format.h"
#include "giza_model.h"
#include "giza_query.h"
#include "giza_store.h"
#include "giza_tui.h"

#ifndef TAM_GIZA_VERSION
#define TAM_GIZA_VERSION "0.1.2"
#endif

#define TAB_COUNT 7

/* Tab order; index 4 is the project list, the rest map directly to
 * giza_view_t values. */
static const char *const TAB_NAMES[TAB_COUNT] = {
    "Inbox", "Today", "Next", "Waiting", "Projects", "Stale", "Search"
};
enum { TAB_PROJECTS = 4 };

typedef enum {
    PROMPT_NONE = 0,
    PROMPT_NEW,
    PROMPT_SEARCH,
    PROMPT_RESUME,
    PROMPT_EDIT_STATE,
    PROMPT_EDIT_PROJECT,
    PROMPT_EDIT_PRIORITY,
    PROMPT_EDIT_SCHEDULED,
    PROMPT_EDIT_DUE,
    PROMPT_EDIT_WAIT_UNTIL,
    PROMPT_EDIT_WAITING_ON,
    PROMPT_EDIT_RESUME,
    PROMPT_EDIT_TAGS
} prompt_kind_t;

typedef enum {
    CONFIRM_NONE = 0,
    CONFIRM_CANCEL_TASK,
    CONFIRM_CONFLICT
} confirm_kind_t;

/* Clarify/edit prompt sequence, seeded from the task; freed when
 * the sequence applies or is abandoned. */
typedef struct {
    char *state;
    char *project;
    char *priority;
    char *scheduled;
    char *due;
    char *wait_until;
    char *waiting_on;
    char *resume;
    char *tags;
} edit_fields_t;

struct giza_tui_app {
    char              *ws_path;
    char               today[11];
    giza_workspace_t   ws;
    tam_tui_actions_t *actions;
    tam_tui_t         *tui;
    tam_tty_t         *tty;      /* NULL for in-memory screens */
    bool               quit;

    int                tab;      /* 0..TAB_COUNT-1 */
    bool               detail;   /* task detail shows instead of list */
    tam_tui_list_t     list;
    tam_tui_view_t     view;
    giza_query_result_t rows;
    giza_project_list_t projects;
    char              *selected_id;
    char              *project_filter; /* slug or id, or NULL */
    char              *search_text;    /* or NULL */
    char               message[512];

    prompt_kind_t      prompt;
    confirm_kind_t     confirm;
    char              *pending_id;     /* task the prompt/confirm is about */
    edit_fields_t      edit;

    /* Detail view lines, rebuilt when the shown task changes. */
    char             **lines;
    int               *line_roles;
    size_t             lines_len;

    /* Row scratch, valid until the next row call. */
    char               cellbuf[6][192];
};

/* tam-giza's own keys. The shared app keys use the standard action
 * ids (guidance, execute, quit, cancel, pause) as tam-view does,
 * so user key files and --binds agree with the standard Ctrl map;
 * the list keys (movement, Enter, Ctrl+F, Tab, Alt+1..) come from
 * tam_tui_actions_add_list. Every string must outlive the actions. */
static const tam_tui_action_t app_actions[] = {
    {"guidance", "Guide", {"g", "Ctrl+G"}, TAM_TUI_HINT},
    {"quit", "Quit", {"q", "Ctrl+Q"}, TAM_TUI_HINT},
    {"execute", "Commands", {"Ctrl+E"}, TAM_TUI_HINT},
    {"cancel", "Cancel", {"Escape"}, 0},
    {"pause", "Pause", {"Ctrl+P"}, 0},
};

static const tam_tui_action_t own_actions[] = {
    {"new", "New task", {"Ctrl+N"}, TAM_TUI_HINT | TAM_TUI_MENU},
    {"edit", "Clarify / edit", {"e"}, TAM_TUI_HINT | TAM_TUI_MENU},
    {"done", "Mark done", {"d"}, TAM_TUI_HINT | TAM_TUI_MENU},
    {"cancel-task", "Cancel task", {"x"}, TAM_TUI_MENU},
    {"resume-note", "Resume note", {"r"}, TAM_TUI_MENU},
    {"edit-body", "Edit body in $EDITOR", {"B"}, TAM_TUI_MENU},
    {"reload", "Reload workspace", {"R"}, TAM_TUI_MENU},
};

static const tam_tui_column_t task_columns[] = {
    {{14, 0, 2}, .header = "ID"},
    {{8, 0, 1}, .header = "State"},
    {{13, 0, 1}, .header = "Project"},
    {{10, 0, 0}, .header = "Due"},
    {{18, 1, 0}, .header = "Task"},
};

static const tam_tui_column_t project_columns[] = {
    {{16, 0, 2}, .header = "Project"},
    {{9, 0, 1}, .header = "Status"},
    {{5, 0, 0}, .right = true, .header = "Open"},
    {{5, 0, 0}, .right = true, .header = "Doing"},
    {{6, 0, 0}, .right = true, .header = "Wait"},
    {{14, 1, 0}, .header = "Name"},
};

static void set_message(giza_tui_app_t *app, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(app->message, sizeof(app->message), fmt, ap);
    va_end(ap);
}

static char *xstrdup(const char *s)
{
    return s != NULL ? strdup(s) : NULL;
}

static char *xstrndup(const char *s, size_t n)
{
    char *copy = malloc(n + 1);
    if (copy == NULL) return NULL;
    memcpy(copy, s, n);
    copy[n] = '\0';
    return copy;
}

static void edit_fields_free(edit_fields_t *f)
{
    free(f->state);
    free(f->project);
    free(f->priority);
    free(f->scheduled);
    free(f->due);
    free(f->wait_until);
    free(f->waiting_on);
    free(f->resume);
    free(f->tags);
    memset(f, 0, sizeof(*f));
}

static int write_binds(void *ctx, const char *bytes, size_t len)
{
    return fwrite(bytes, 1, len, (FILE *)ctx) == len ? 0 : -1;
}

/* The actions in effect, or NULL when even the quit key cannot be
 * built (mirrors tam-view's view_actions). errbuf carries the first
 * key-file problem, if any. */
static tam_tui_actions_t *build_actions(char *errbuf, size_t errcap)
{
    tam_tui_actions_t *actions = tam_tui_actions_new("tam-giza");
    if (actions == NULL) return NULL;
    if (tam_tui_actions_add(actions, "default", app_actions,
                           sizeof(app_actions) / sizeof(app_actions[0])) < 0 ||
        tam_tui_actions_add_list(actions, "default") < 0 ||
        tam_tui_actions_add(actions, "default", own_actions,
                            sizeof(own_actions) / sizeof(own_actions[0])) < 0) {
        tam_tui_actions_free(actions);
        return NULL;
    }
    if (tam_tui_actions_load(actions, true, NULL, errbuf, errcap) < 0) {
        char key[64];
        if (!tam_tui_actions_key(actions, "default", "quit",
                                 key, sizeof(key))) {
            tam_tui_actions_free(actions);
            return NULL;
        }
    }
    return actions;
}

int giza_tui_print_binds(FILE *out)
{
    char err[256] = "";
    tam_tui_actions_t *actions = build_actions(err, sizeof(err));
    if (err[0] != '\0')
        fprintf(stderr, "tam-giza: %s\n", err);
    if (actions == NULL) return 1;
    int rc = tam_tui_actions_binds(actions, write_binds, out);
    tam_tui_actions_free(actions);
    return rc == 0 ? 0 : 1;
}

static void refresh(giza_tui_app_t *app);

static void detail_lines_free(giza_tui_app_t *app)
{
    for (size_t i = 0; i < app->lines_len; i++) free(app->lines[i]);
    free(app->lines);
    free(app->line_roles);
    app->lines = NULL;
    app->line_roles = NULL;
    app->lines_len = 0;
    memset(&app->view, 0, sizeof(app->view));
}

static void edit_abandon(giza_tui_app_t *app)
{
    edit_fields_free(&app->edit);
    /* A pending conflict owns pending_id now; its answer frees it. */
    if (app->confirm == CONFIRM_NONE) {
        free(app->pending_id);
        app->pending_id = NULL;
    }
    app->prompt = PROMPT_NONE;
}

giza_tui_app_t *giza_tui_app_open(const char *workspace, const char *today,
                                  char *errbuf, size_t errcap)
{
    giza_tui_app_t *app = calloc(1, sizeof(*app));
    struct stat st;
    char *conf;
    giza_parse_err_t perr;
    giza_err_t err;
    char keyerr[256] = "";

    if (app == NULL || workspace == NULL) {
        if (errbuf != NULL && errcap > 0)
            snprintf(errbuf, errcap, "out of memory");
        free(app);
        return NULL;
    }
    app->ws_path = xstrdup(workspace);
    conf = tam_path_join(workspace, "giza.conf");
    if (conf == NULL || stat(conf, &st) != 0) {
        if (errbuf != NULL && errcap > 0)
            snprintf(errbuf, errcap,
                     "workspace not initialized at %s (run 'tam-giza init')",
                     workspace);
        free(conf);
        free(app->ws_path);
        free(app);
        return NULL;
    }
    free(conf);
    giza_workspace_init(&app->ws);
    memset(&perr, 0, sizeof(perr));
    err = giza_workspace_load(workspace, &app->ws, &perr);
    if (err != GIZA_OK) {
        if (errbuf != NULL && errcap > 0) {
            if (perr.message[0] != '\0')
                snprintf(errbuf, errcap, "%s: %s (line %zu)",
                         workspace, perr.message, perr.line);
            else
                snprintf(errbuf, errcap, "load workspace: %s",
                         giza_err_str(err));
        }
        giza_workspace_free(&app->ws);
        free(app->ws_path);
        free(app);
        return NULL;
    }
    if (today != NULL && today[0] != '\0') {
        if (!giza_valid_date(today) || strlen(today) != 10) {
            if (errbuf != NULL && errcap > 0)
                snprintf(errbuf, errcap,
                         "invalid date '%s' (expected YYYY-MM-DD)", today);
            giza_workspace_free(&app->ws);
            free(app->ws_path);
            free(app);
            return NULL;
        }
        memcpy(app->today, today, 11);
    } else if (giza_today_local(app->today) != GIZA_OK) {
        if (errbuf != NULL && errcap > 0)
            snprintf(errbuf, errcap, "cannot read current date");
        giza_workspace_free(&app->ws);
        free(app->ws_path);
        free(app);
        return NULL;
    }
    app->actions = build_actions(keyerr, sizeof(keyerr));
    if (app->actions == NULL) {
        if (errbuf != NULL && errcap > 0)
            snprintf(errbuf, errcap, "cannot build key bindings");
        giza_workspace_free(&app->ws);
        free(app->ws_path);
        free(app);
        return NULL;
    }
    if (keyerr[0] != '\0')
        set_message(app, "%s", keyerr);
    app->tab = 1; /* Today, like the CLI `list` default. */
    refresh(app);
    return app;
}

void giza_tui_app_free(giza_tui_app_t *app)
{
    if (app == NULL) return;
    giza_query_result_free(&app->rows);
    giza_project_list_free(&app->projects);
    detail_lines_free(app);
    edit_abandon(app);
    free(app->selected_id);
    free(app->project_filter);
    free(app->search_text);
    tam_tui_actions_free(app->actions);
    giza_workspace_free(&app->ws);
    free(app->ws_path);
    free(app);
}

void giza_tui_app_attach(giza_tui_app_t *app, tam_tui_t *tui,
                         tam_tty_t *tty)
{
    app->tui = tui;
    app->tty = tty;
    tam_tui_use(tui, app->actions, "default");
}

tam_tui_actions_t *giza_tui_app_actions(giza_tui_app_t *app)
{
    return app != NULL ? app->actions : NULL;
}

bool giza_tui_app_quit(const giza_tui_app_t *app)
{
    return app != NULL && app->quit;
}

void giza_tui_app_message(giza_tui_app_t *app, const char *message)
{
    if (app != NULL)
        snprintf(app->message, sizeof(app->message), "%s",
                 message != NULL ? message : "");
}

static size_t row_count(const giza_tui_app_t *app)
{
    return app->tab == TAB_PROJECTS ? app->projects.len : app->rows.len;
}

static giza_task_t *selected_task(giza_tui_app_t *app)
{
    if (app->tab == TAB_PROJECTS || app->list.current >= app->rows.len)
        return NULL;
    return (giza_task_t *)app->rows.items[app->list.current].task;
}

/* Re-run the current view's query, keeping the selection on the
 * same persistent ID when it is still in the view. */
static void refresh(giza_tui_app_t *app)
{
    char *want = xstrdup(app->selected_id);
    size_t index = 0;

    giza_query_result_free(&app->rows);
    giza_project_list_free(&app->projects);
    memset(&app->rows, 0, sizeof(app->rows));
    memset(&app->projects, 0, sizeof(app->projects));

    if (app->tab == TAB_PROJECTS) {
        if (giza_query_projects(&app->ws, app->today, -1,
                                &app->projects) != GIZA_OK)
            set_message(app, "query failed");
        tam_tui_list_set(&app->list, app->projects.len, SIZE_MAX);
    } else {
        static const giza_view_t view_of_tab[TAB_COUNT] = {
            GIZA_VIEW_INBOX, GIZA_VIEW_TODAY, GIZA_VIEW_NEXT,
            GIZA_VIEW_WAITING, GIZA_VIEW_INBOX /* projects: unused */,
            GIZA_VIEW_STALE, GIZA_VIEW_SEARCH
        };
        giza_query_filter_t filter;
        memset(&filter, 0, sizeof(filter));
        filter.today = app->today;
        filter.project_ref = app->project_filter;
        filter.search = app->tab == 6 ? app->search_text : NULL;
        filter.stale_days = -1;
        if (giza_query_tasks(&app->ws, view_of_tab[app->tab], &filter,
                             &app->rows) != GIZA_OK) {
            set_message(app, "query failed");
        }
        if (want != NULL) {
            for (size_t i = 0; i < app->rows.len; i++) {
                if (strcmp(app->rows.items[i].task->id, want) == 0) {
                    index = i;
                    break;
                }
            }
        }
        tam_tui_list_set(&app->list, app->rows.len, index);
        free(app->selected_id);
        app->selected_id = app->rows.len > 0
            ? xstrdup(app->rows.items[app->list.current].task->id) : NULL;
    }
    free(want);
    if (app->detail) {
        app->detail = false;
        detail_lines_free(app);
    }
}

/* Reload the workspace from disk into a fresh struct first, so a
 * parse failure keeps the in-memory copy. Selection ID survives. */
static bool reload_workspace(giza_tui_app_t *app)
{
    giza_workspace_t fresh;
    giza_parse_err_t perr;
    giza_err_t err;

    giza_workspace_init(&fresh);
    memset(&perr, 0, sizeof(perr));
    err = giza_workspace_load(app->ws_path, &fresh, &perr);
    if (err != GIZA_OK) {
        set_message(app, "reload failed: %s",
                    perr.message[0] != '\0' ? perr.message
                                            : giza_err_str(err));
        giza_workspace_free(&fresh);
        return false;
    }
    giza_workspace_free(&app->ws);
    app->ws = fresh;
    app->detail = false;
    detail_lines_free(app);
    refresh(app);
    set_message(app, "workspace reloaded");
    return true;
}

/* Advisory WIP warning text when over the limit, else NULL.
 * The returned buffer is app-owned scratch. */
static const char *wip_warning(giza_tui_app_t *app,
                               const giza_project_t *project)
{
    static char buf[160];
    giza_wip_status_t wip = giza_query_wip(&app->ws);
    const char *who = "overall";

    if (project != NULL) {
        size_t doing = 0;
        int limit = project->wip_limit >= 0 ? project->wip_limit
                                            : app->ws.default_wip_limit;
        for (size_t i = 0; i < app->ws.tasks_len; i++) {
            const giza_task_t *task = &app->ws.tasks[i];
            if (task->state == GIZA_TASK_DOING &&
                task->project_id != NULL &&
                strcmp(task->project_id, project->id) == 0)
                doing++;
        }
        wip.count = doing;
        wip.limit = limit;
        wip.exceeded = limit > 0 && doing > (size_t)limit;
        who = project->slug != NULL ? project->slug : project->id;
        if (who == NULL) who = "overall";
    }
    if (!wip.exceeded) return NULL;
    snprintf(buf, sizeof(buf), "Warning: %s WIP limit %d exceeded (%zu doing)",
             who, wip.limit, wip.count);
    return buf;
}

/* Save one task. On conflict, asks (yes = save a conflict copy and
 * reload, no = keep the local edits and warn). Returns 0 saved,
 * 1 conflict pending, -1 failed (message set). */
static int save_task(giza_tui_app_t *app, tam_tui_t *tui, giza_task_t *task)
{
    giza_err_t err = giza_save_task(&app->ws, task, false);

    if (err == GIZA_OK) return 0;
    if (err == GIZA_ERR_CONFLICT) {
        free(app->pending_id);
        app->pending_id = xstrdup(task->id);
        app->confirm = CONFIRM_CONFLICT;
        set_message(app, "Conflict: %s changed on disk", task->id);
        tam_tui_confirm(tui, "Save a conflict copy and reload?", false);
        return 1;
    }
    if (err == GIZA_ERR_UNSUPPORTED_FORMAT)
        set_message(app, "%s uses a newer format; read-only", task->id);
    else
        set_message(app, "save failed: %s", giza_err_str(err));
    return -1;
}

/* After a successful save of `task`: refresh the view, then report
 * `done_msg` plus any advisory WIP warning. */
static void saved(giza_tui_app_t *app, const char *done_msg,
                  const giza_project_t *project)
{
    const char *wip = wip_warning(app, project);
    char warn[160] = "";
    if (wip != NULL) snprintf(warn, sizeof(warn), "%s", wip);
    refresh(app);
    if (warn[0] != '\0')
        set_message(app, "%s. %s", done_msg, warn);
    else
        set_message(app, "%s", done_msg);
}

static int open_prompt(tam_tui_t *tui, const char *label,
                       const char *initial, const char *submit)
{
    const tam_tui_prompt_options_t options = {
        .label = label, .initial = initial, .submit = submit
    };
    return tam_tui_prompt(tui, &options);
}

static giza_project_t *task_project(giza_tui_app_t *app, giza_task_t *task)
{
    if (task->project_id == NULL) return NULL;
    return giza_workspace_find_project(&app->ws, task->project_id);
}

static bool editable(giza_tui_app_t *app, giza_task_t *task,
                     const char *what)
{
    if (task == NULL) {
        set_message(app, "no task selected");
        return false;
    }
    if (task->read_only || task->format_version > GIZA_FORMAT_VERSION) {
        set_message(app, "%s: %s uses a newer format; read-only",
                    what, task->id);
        return false;
    }
    return true;
}

static void start_new(giza_tui_app_t *app, tam_tui_t *tui)
{
    free(app->pending_id);
    app->pending_id = NULL;
    app->prompt = PROMPT_NEW;
    if (open_prompt(tui, "New task title", "", "Capture") < 0) {
        app->prompt = PROMPT_NONE;
        set_message(app, "cannot open prompt");
    }
}

static void finish_new(giza_tui_app_t *app, const char *title)
{
    giza_task_t task;
    giza_task_t *added = NULL;
    char idbuf[32];
    char now[21];
    giza_err_t err;
    char done[256];

    if (title == NULL || title[0] == '\0') {
        set_message(app, "new task cancelled (blank title)");
        return;
    }
    if (giza_workspace_next_task_id(&app->ws, app->today, idbuf) != GIZA_OK ||
        giza_now_utc(now) != GIZA_OK) {
        set_message(app, "cannot create task");
        return;
    }
    giza_task_init(&task);
    err = giza_set_str(&task.id, idbuf);
    if (err == GIZA_OK) err = giza_set_str(&task.title, title);
    if (err == GIZA_OK) err = giza_set_str(&task.created_at, now);
    if (err == GIZA_OK) err = giza_set_str(&task.updated_at, now);
    task.state = GIZA_TASK_INBOX;
    if (err == GIZA_OK)
        err = giza_workspace_add_task(&app->ws, &task, &added);
    if (err != GIZA_OK) {
        set_message(app, "cannot create task: %s", giza_err_str(err));
        giza_task_free(&task);
        return;
    }
    snprintf(done, sizeof(done), "captured %s", idbuf);
    free(app->selected_id);
    app->selected_id = xstrdup(idbuf);
    if (save_task(app, app->tui, added) == 0)
        saved(app, done, NULL);
    else /* Adding a task may have moved the task array. */
        refresh(app);
}

static void start_resume(giza_tui_app_t *app, tam_tui_t *tui)
{
    giza_task_t *task = selected_task(app);
    if (!editable(app, task, "resume note")) return;
    free(app->pending_id);
    app->pending_id = xstrdup(task->id);
    app->prompt = PROMPT_RESUME;
    if (open_prompt(tui, "Resume note (blank: clear)",
                    task->resume_note != NULL ? task->resume_note : "",
                    "Keep") < 0) {
        edit_abandon(app);
        set_message(app, "cannot open prompt");
    }
}

static void finish_resume(giza_tui_app_t *app, tam_tui_t *tui,
                          const char *text)
{
    giza_task_t *task = app->pending_id != NULL
        ? giza_workspace_find_task(&app->ws, app->pending_id) : NULL;
    char now[21];
    char done[256];

    edit_abandon(app);
    if (task == NULL || giza_now_utc(now) != GIZA_OK) {
        set_message(app, "resume note failed");
        return;
    }
    if (giza_set_str(&task->resume_note,
                     text != NULL && text[0] != '\0' ? text : NULL) != GIZA_OK ||
        giza_set_str(&task->updated_at, now) != GIZA_OK) {
        set_message(app, "resume note failed");
        return;
    }
    task->dirty = true;
    snprintf(done, sizeof(done), "%s resume note saved", task->id);
    {
        giza_project_t *project = task_project(app, task);
        if (save_task(app, tui, task) == 0)
            saved(app, done, project);
    }
}

/* Tags prompt initial: "alpha, beta" or "". Caller frees. */
static char *join_tags(const giza_task_t *task)
{
    size_t total = 1;
    char *joined;
    size_t pos = 0;

    for (size_t i = 0; i < task->tags.len; i++)
        total += strlen(task->tags.items[i]) + 2;
    joined = malloc(total);
    if (joined == NULL) return NULL;
    joined[0] = '\0';
    for (size_t i = 0; i < task->tags.len; i++) {
        int n = snprintf(joined + pos, total - pos, "%s%s",
                         i > 0 ? ", " : "", task->tags.items[i]);
        if (n > 0) pos += (size_t)n;
    }
    return joined;
}

static void start_edit(giza_tui_app_t *app, tam_tui_t *tui)
{
    giza_task_t *task = selected_task(app);
    giza_project_t *project;
    const char *slug = "";

    if (!editable(app, task, "edit")) return;
    edit_fields_free(&app->edit);
    project = task_project(app, task);
    if (project != NULL && project->slug != NULL) slug = project->slug;
    else if (task->project_id != NULL) slug = task->project_id;

    app->edit.state = xstrdup(giza_task_state_to_str(task->state));
    app->edit.project = xstrdup(slug);
    app->edit.priority = xstrdup(giza_priority_to_str(task->priority));
    app->edit.scheduled = xstrdup(task->scheduled);
    app->edit.due = xstrdup(task->due);
    app->edit.wait_until = xstrdup(task->wait_until);
    app->edit.waiting_on = xstrdup(task->waiting_on);
    app->edit.resume = xstrdup(task->resume_note);
    app->edit.tags = join_tags(task);
    if (app->edit.state == NULL || app->edit.project == NULL ||
        app->edit.priority == NULL) {
        edit_fields_free(&app->edit);
        set_message(app, "edit failed: out of memory");
        return;
    }
    /* Optional fields may stay NULL; prompts then start blank. */
    free(app->pending_id);
    app->pending_id = xstrdup(task->id);
    app->prompt = PROMPT_EDIT_STATE;
    if (open_prompt(tui,
                    "State (inbox/next/doing/waiting/someday/done/cancelled)",
                    app->edit.state, "Next") < 0) {
        edit_abandon(app);
        set_message(app, "cannot open prompt");
    }
}

/* Open the prompt after `kind`, or apply when the sequence ends. */
static void edit_advance(giza_tui_app_t *app, tam_tui_t *tui,
                         prompt_kind_t kind);

static void apply_edit(giza_tui_app_t *app, tam_tui_t *tui)
{
    giza_task_t *task = app->pending_id != NULL
        ? giza_workspace_find_task(&app->ws, app->pending_id) : NULL;
    edit_fields_t *f = &app->edit;
    giza_task_state_t state;
    giza_priority_t priority;
    const giza_project_t *project = NULL;
    giza_str_list_t tags;
    char now[21];
    char done[256];
    giza_project_t *own_project;

    if (task == NULL) {
        set_message(app, "edit failed: task not found");
        return;
    }
    /* Validate everything before touching the task. */
    if (!giza_task_state_from_str(f->state != NULL ? f->state : "", &state)) {
        set_message(app, "edit failed: invalid state '%s'",
                    f->state != NULL ? f->state : "");
        return;
    }
    if (f->project != NULL && f->project[0] != '\0') {
        project = giza_workspace_resolve_project_const(&app->ws, f->project);
        if (project == NULL) {
            set_message(app, "edit failed: project '%s' not found", f->project);
            return;
        }
    }
    if (!giza_priority_from_str(f->priority != NULL ? f->priority : "",
                                &priority)) {
        set_message(app, "edit failed: invalid priority '%s'",
                    f->priority != NULL ? f->priority : "");
        return;
    }
    if ((f->scheduled != NULL && f->scheduled[0] != '\0' &&
         !giza_valid_date(f->scheduled)) ||
        (f->due != NULL && f->due[0] != '\0' && !giza_valid_date(f->due)) ||
        (f->wait_until != NULL && f->wait_until[0] != '\0' &&
         !giza_valid_date(f->wait_until))) {
        set_message(app, "edit failed: dates must be YYYY-MM-DD");
        return;
    }
    memset(&tags, 0, sizeof(tags));
    if (f->tags != NULL) {
        const char *p = f->tags;
        while (*p != '\0') {
            const char *comma = strchr(p, ',');
            const char *end = comma != NULL ? comma : p + strlen(p);
            while (p < end && (*p == ' ' || *p == '\t')) p++;
            while (end > p && (end[-1] == ' ' || end[-1] == '\t')) end--;
            if (end > p &&
                giza_str_list_push(&tags, p, (size_t)(end - p)) != GIZA_OK) {
                giza_str_list_free(&tags);
                set_message(app, "edit failed: out of memory");
                return;
            }
            if (comma == NULL) break;
            p = comma + 1;
        }
    }
    if (giza_now_utc(now) != GIZA_OK) {
        giza_str_list_free(&tags);
        set_message(app, "edit failed: cannot read current time");
        return;
    }

    /* Apply. Only out-of-memory can fail from here. */
    giza_set_str(&task->project_id, project != NULL ? project->id : NULL);
    task->priority = priority;
    giza_set_str(&task->scheduled,
                 f->scheduled != NULL && f->scheduled[0] != '\0'
                     ? f->scheduled : NULL);
    giza_set_str(&task->due,
                 f->due != NULL && f->due[0] != '\0' ? f->due : NULL);
    giza_set_str(&task->wait_until,
                 f->wait_until != NULL && f->wait_until[0] != '\0'
                     ? f->wait_until : NULL);
    giza_set_str(&task->waiting_on,
                 f->waiting_on != NULL && f->waiting_on[0] != '\0'
                     ? f->waiting_on : NULL);
    giza_set_str(&task->resume_note,
                 f->resume != NULL && f->resume[0] != '\0' ? f->resume : NULL);
    giza_str_list_free(&task->tags);
    task->tags = tags;
    giza_task_set_state(task, state, now);
    task->dirty = true;
    own_project = task_project(app, task);
    snprintf(done, sizeof(done), "%s updated", task->id);
    if (save_task(app, tui, task) == 0)
        saved(app, done, own_project);
}

static bool prompt_or_abandon(giza_tui_app_t *app, tam_tui_t *tui,
                              prompt_kind_t kind, const char *label,
                              const char *initial)
{
    app->prompt = kind;
    if (open_prompt(tui, label, initial != NULL ? initial : "", "Next") < 0) {
        edit_abandon(app);
        set_message(app, "cannot open prompt");
        return false;
    }
    return true;
}

static void edit_advance(giza_tui_app_t *app, tam_tui_t *tui,
                         prompt_kind_t kind)
{
    edit_fields_t *f = &app->edit;

    switch (kind) {
    case PROMPT_EDIT_STATE:
        prompt_or_abandon(app, tui, PROMPT_EDIT_PROJECT,
                          "Project slug (blank: none)", f->project);
        break;
    case PROMPT_EDIT_PROJECT:
        prompt_or_abandon(app, tui, PROMPT_EDIT_PRIORITY,
                          "Priority (none/low/medium/high)", f->priority);
        break;
    case PROMPT_EDIT_PRIORITY:
        prompt_or_abandon(app, tui, PROMPT_EDIT_SCHEDULED,
                          "Scheduled YYYY-MM-DD (blank: none)", f->scheduled);
        break;
    case PROMPT_EDIT_SCHEDULED:
        prompt_or_abandon(app, tui, PROMPT_EDIT_DUE,
                          "Due YYYY-MM-DD (blank: none)", f->due);
        break;
    case PROMPT_EDIT_DUE:
        prompt_or_abandon(app, tui, PROMPT_EDIT_WAIT_UNTIL,
                          "Wait until YYYY-MM-DD (blank: none)",
                          f->wait_until);
        break;
    case PROMPT_EDIT_WAIT_UNTIL:
        prompt_or_abandon(app, tui, PROMPT_EDIT_WAITING_ON,
                          "Waiting on (blank: clear)", f->waiting_on);
        break;
    case PROMPT_EDIT_WAITING_ON:
        prompt_or_abandon(app, tui, PROMPT_EDIT_RESUME,
                          "Resume note (blank: clear)", f->resume);
        break;
    case PROMPT_EDIT_RESUME:
        prompt_or_abandon(app, tui, PROMPT_EDIT_TAGS,
                          "Tags, comma separated (blank: none)", f->tags);
        break;
    case PROMPT_EDIT_TAGS:
        apply_edit(app, tui);
        edit_abandon(app);
        break;
    default:
        edit_abandon(app);
        break;
    }
}

static void do_done(giza_tui_app_t *app, tam_tui_t *tui)
{
    giza_task_t *task = selected_task(app);
    giza_str_list_t unblocked;
    char now[21];
    char done[512];
    size_t pos;

    if (!editable(app, task, "done")) return;
    if (giza_now_utc(now) != GIZA_OK ||
        giza_task_set_state(task, GIZA_TASK_DONE, now) != GIZA_OK) {
        set_message(app, "cannot complete %s", task->id);
        return;
    }
    memset(&unblocked, 0, sizeof(unblocked));
    (void)giza_find_unblocked_by(&app->ws, task->id, app->today, &unblocked);
    task->dirty = true;
    pos = (size_t)snprintf(done, sizeof(done), "%s -> done", task->id);
    for (size_t i = 0; i < unblocked.len && pos < sizeof(done) - 1; i++) {
        int n = snprintf(done + pos, sizeof(done) - pos, "%s%s",
                         i == 0 ? "; unblocked: " : ", ",
                         unblocked.items[i]);
        if (n > 0) pos += (size_t)n;
    }
    giza_str_list_free(&unblocked);
    {
        giza_project_t *project = task_project(app, task);
        if (save_task(app, tui, task) == 0)
            saved(app, done, project);
    }
}

static void do_cancel_task(giza_tui_app_t *app, tam_tui_t *tui, bool yes)
{
    giza_task_t *task = app->pending_id != NULL
        ? giza_workspace_find_task(&app->ws, app->pending_id) : NULL;
    char now[21];
    char done[256];

    free(app->pending_id);
    app->pending_id = NULL;
    app->confirm = CONFIRM_NONE;
    if (!yes) {
        set_message(app, "cancel task aborted");
        return;
    }
    if (task == NULL || giza_now_utc(now) != GIZA_OK ||
        giza_task_set_state(task, GIZA_TASK_CANCELLED, now) != GIZA_OK) {
        set_message(app, "cannot cancel task");
        return;
    }
    task->dirty = true;
    snprintf(done, sizeof(done), "%s -> cancelled", task->id);
    {
        giza_project_t *project = task_project(app, task);
        if (save_task(app, tui, task) == 0)
            saved(app, done, project);
    }
}

static void answer_confirm(giza_tui_app_t *app, tam_tui_t *tui, bool yes)
{
    confirm_kind_t kind = app->confirm;

    if (kind == CONFIRM_CANCEL_TASK) {
        do_cancel_task(app, tui, yes);
        return;
    }
    app->confirm = CONFIRM_NONE;
    if (kind != CONFIRM_CONFLICT) return;
    if (!yes) {
        free(app->pending_id);
        app->pending_id = NULL;
        set_message(app, "conflict kept: press R to reload and discard "
                         "your edits, or save again to retry");
        return;
    }
    {
        const char *id = app->pending_id != NULL ? app->pending_id
                                                  : app->selected_id;
        giza_task_t *task = id != NULL
            ? giza_workspace_find_task(&app->ws, id) : NULL;
        char *copy_path = NULL;
        giza_err_t err = task != NULL
            ? giza_task_save_conflict_copy(&app->ws, task, &copy_path)
            : GIZA_ERR_INVALID;
        free(app->pending_id);
        app->pending_id = NULL;
        if (err != GIZA_OK) {
            set_message(app, "conflict copy failed: %s; edits kept in memory",
                        giza_err_str(err));
            return;
        }
        if (reload_workspace(app))
            set_message(app, "conflict copy saved to %s; workspace reloaded",
                        copy_path);
        free(copy_path);
    }
}

static char *read_whole_file(const char *path, size_t *out_len)
{
    FILE *fp = fopen(path, "rb");
    char *buf = NULL;
    size_t len = 0, cap = 0;

    if (fp == NULL) return NULL;
    for (;;) {
        size_t want;
        if (len == cap) {
            size_t bigger = cap != 0 ? cap * 2 : 4096;
            char *grown = realloc(buf, bigger);
            if (grown == NULL) { free(buf); fclose(fp); return NULL; }
            buf = grown;
            cap = bigger;
        }
        want = fread(buf + len, 1, cap - len, fp);
        if (want == 0) break;
        len += want;
        if (len > 4u * 1024u * 1024u) { free(buf); fclose(fp); return NULL; }
    }
    bool failed = ferror(fp);
    if (fclose(fp) != 0 || failed || memchr(buf, 0, len)) {
        free(buf);
        return NULL;
    }
    buf[len] = '\0';
    if (out_len != NULL) *out_len = len;
    return buf;
}

/* Body editing: $VISUAL/$EDITOR on a temp file while the TUI is
 * suspended, then atomic reload through the normal save path. */
static void edit_body(giza_tui_app_t *app, tam_tui_t *tui)
{
    giza_task_t *task = selected_task(app);
    char tmpl[] = "/tmp/tam-giza-body-XXXXXX";
    char now[21];
    char done[256];
    char cmd[1024];
    const char *editor;
    char *content;
    size_t len = 0;
    int fd;
    FILE *fp;
    int rc;

    if (!editable(app, task, "body")) return;
    if (app->tty == NULL) {
        set_message(app, "editing the body needs a real terminal");
        return;
    }
    fd = mkstemp(tmpl);
    if (fd < 0) {
        set_message(app, "cannot create temp file");
        return;
    }
    fp = fdopen(fd, "w");
    if (fp == NULL) {
        close(fd);
        unlink(tmpl);
        set_message(app, "cannot create temp file");
        return;
    }
    bool failed = task->body_len &&
        fwrite(task->body, 1, task->body_len, fp) != task->body_len;
    if (fclose(fp) != 0 || failed) {
        unlink(tmpl);
        set_message(app, "cannot write temp file");
        return;
    }

    editor = getenv("VISUAL");
    if (editor == NULL || editor[0] == '\0') editor = getenv("EDITOR");
    if (editor == NULL || editor[0] == '\0') editor = "vi";
    if (snprintf(cmd, sizeof(cmd), "%s %s", editor, tmpl) >= (int)sizeof(cmd)) {
        unlink(tmpl);
        set_message(app, "editor command too long");
        return;
    }
    (void)tam_tui_suspend(tui);
    rc = system(cmd);
    (void)tam_tui_resume(tui);
    tam_tui_invalidate(tui);
    if (rc != 0) {
        unlink(tmpl);
        set_message(app, "editor failed; body unchanged");
        return;
    }

    content = read_whole_file(tmpl, &len);
    unlink(tmpl);
    if (content == NULL) {
        set_message(app, "cannot read edited body");
        return;
    }
    if (task->body_len == len && (!len || memcmp(task->body, content, len) == 0)) {
        free(content);
        set_message(app, "body unchanged");
        return;
    }
    if (giza_now_utc(now) != GIZA_OK ||
        giza_set_str_len(&task->body, &task->body_len, content, len) != GIZA_OK ||
        giza_set_str(&task->updated_at, now) != GIZA_OK) {
        free(content);
        set_message(app, "body edit failed");
        return;
    }
    free(content);
    task->dirty = true;
    app->detail = false;
    detail_lines_free(app);
    snprintf(done, sizeof(done), "%s body saved", task->id);
    {
        giza_project_t *project = task_project(app, task);
        if (save_task(app, tui, task) == 0)
            saved(app, done, project);
    }
}

static bool detail_push(giza_tui_app_t *app, const char *text, int role)
{
    char **lines = realloc(app->lines, (app->lines_len + 1) * sizeof(*lines));
    int *roles;
    if (lines == NULL) return false;
    app->lines = lines;
    roles = realloc(app->line_roles, (app->lines_len + 1) * sizeof(*roles));
    if (roles == NULL) return false;
    app->line_roles = roles;
    app->lines[app->lines_len] = xstrdup(text != NULL ? text : "");
    if (app->lines[app->lines_len] == NULL) return false;
    app->line_roles[app->lines_len] = role;
    app->lines_len++;
    return true;
}

static bool detail_pushf(giza_tui_app_t *app, int role, const char *fmt, ...)
{
    char buf[1200];
    va_list ap;
    int n;

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n < 0) return false;
    buf[sizeof(buf) - 1] = '\0';
    return detail_push(app, buf, role);
}

/* Build the detail/notes lines for the selected task. */
static void detail_build(giza_tui_app_t *app)
{
    giza_task_t *task = selected_task(app);
    const giza_project_t *project = app->rows.len > app->list.current
        ? app->rows.items[app->list.current].project : NULL;
    const giza_task_row_t *row = app->rows.len > app->list.current
        ? &app->rows.items[app->list.current] : NULL;
    giza_wait_info_t wait;
    char meta[1200];
    size_t pos;

    detail_lines_free(app);
    if (task == NULL) { app->detail = false; return; }

    detail_push(app, task->title, TAM_TUI_ROLE_TITLE);
    detail_pushf(app, TAM_TUI_ROLE_DIM, "%s  state: %s  priority: %s",
                 task->id, giza_task_state_to_str(task->state),
                 giza_priority_to_str(task->priority));

    pos = 0;
    meta[0] = '\0';
    pos += (size_t)snprintf(meta + pos, sizeof(meta) - pos, "Project: ");
    if (project != NULL)
        pos += (size_t)snprintf(meta + pos, sizeof(meta) - pos, "%s (%s)",
                                project->slug != NULL ? project->slug : "-",
                                project->name != NULL ? project->name : "-");
    else
        pos += (size_t)snprintf(meta + pos, sizeof(meta) - pos, "none");
    if (task->scheduled != NULL)
        pos += (size_t)snprintf(meta + pos, sizeof(meta) - pos,
                                "  Scheduled: %s", task->scheduled);
    if (task->due != NULL)
        pos += (size_t)snprintf(meta + pos, sizeof(meta) - pos,
                                "  Due: %s", task->due);
    if (task->wait_until != NULL)
        pos += (size_t)snprintf(meta + pos, sizeof(meta) - pos,
                                "  Wait until: %s", task->wait_until);
    detail_push(app, meta, 0);

    if (task->tags.len > 0) {
        char *joined = join_tags(task);
        detail_pushf(app, 0, "Tags: %s", joined != NULL ? joined : "");
        free(joined);
    }
    if (task->waiting_on != NULL)
        detail_pushf(app, TAM_TUI_ROLE_WARNING, "Waiting on: %s",
                     task->waiting_on);

    memset(&wait, 0, sizeof(wait));
    if (giza_task_eval_wait(&app->ws, task, app->today, &wait) == GIZA_OK &&
        wait.reasons != GIZA_WAIT_NONE) {
        char reasons[96];
        const char *text = giza_wait_reasons_to_str(wait.reasons);
        snprintf(reasons, sizeof(reasons), "%s", text);
        detail_pushf(app, TAM_TUI_ROLE_WARNING, "Waiting reasons: %s",
                     reasons);
    }
    giza_wait_info_free(&wait);

    for (size_t i = 0; i < task->blocked_by.len; i++) {
        const char *bid = task->blocked_by.items[i];
        const giza_task_t *blocker =
            giza_workspace_find_task_const(&app->ws, bid);
        if (blocker != NULL)
            detail_pushf(app, 0, "Blocked by: %s %s", bid,
                         blocker->title != NULL ? blocker->title : "");
        else
            detail_pushf(app, TAM_TUI_ROLE_WARNING,
                         "Blocked by: %s (missing)", bid);
    }

    if (row != NULL) {
        if (row->overdue)
            detail_pushf(app, TAM_TUI_ROLE_WARNING, "Overdue (due %s)",
                         task->due != NULL ? task->due : "");
        else if (row->due_today)
            detail_pushf(app, TAM_TUI_ROLE_ACCENT, "Due today");
        detail_pushf(app, TAM_TUI_ROLE_DIM, "Age: %lld days%s",
                     (long long)row->age_days,
                     row->stale ? " (stale)" : "");
    }
    if (task->resume_note != NULL)
        detail_pushf(app, 0, "Resume: %s", task->resume_note);
    if (task->billable || task->visibility == GIZA_VISIBILITY_CLIENT)
        detail_pushf(app, TAM_TUI_ROLE_DIM, "Visibility: %s%s",
                     giza_visibility_to_str(task->visibility),
                     task->billable ? "  Billable: yes" : "");

    detail_push(app, "", 0);
    if (task->body == NULL || task->body_len == 0) {
        detail_push(app, "(no body)", TAM_TUI_ROLE_DIM);
    } else {
        const char *p = task->body;
        const char *end = task->body + task->body_len;
        while (p < end) {
            const char *nl = memchr(p, '\n', (size_t)(end - p));
            const char *line_end = nl != NULL ? nl : end;
            char *line = xstrndup(p, (size_t)(line_end - p));
            if (line == NULL) break;
            detail_push(app, line, 0);
            free(line);
            if (nl == NULL) break;
            p = nl + 1;
        }
    }
    for (size_t i = 0; i < task->unknown_fields.len; i++) {
        detail_pushf(app, TAM_TUI_ROLE_DIM, "%s: %s",
                     task->unknown_fields.items[i].key,
                     task->unknown_fields.items[i].value);
    }
    app->detail = true;
}

static size_t list_count(void *ctx)
{
    return row_count((giza_tui_app_t *)ctx);
}

static void list_row(void *ctx, size_t index, tam_tui_row_t *out)
{
    giza_tui_app_t *app = (giza_tui_app_t *)ctx;

    if (app->tab == TAB_PROJECTS) {
        const giza_project_row_t *row = &app->projects.items[index];
        const giza_project_t *project = row->project;
        snprintf(app->cellbuf[0], sizeof(app->cellbuf[0]), "%s",
                 project->slug != NULL ? project->slug : project->id);
        snprintf(app->cellbuf[1], sizeof(app->cellbuf[1]), "%s",
                 giza_project_status_to_str(project->status));
        snprintf(app->cellbuf[2], sizeof(app->cellbuf[2]), "%zu",
                 row->open_count);
        snprintf(app->cellbuf[3], sizeof(app->cellbuf[3]), "%zu",
                 row->doing_count);
        snprintf(app->cellbuf[4], sizeof(app->cellbuf[4]), "%zu",
                 row->waiting_count);
        snprintf(app->cellbuf[5], sizeof(app->cellbuf[5]), "%s",
                 project->name != NULL ? project->name : "");
        for (int i = 0; i < 6; i++) out->cells[i] = app->cellbuf[i];
        if (row->wip.exceeded) out->role = TAM_TUI_ROLE_WARNING;
        return;
    }

    {
        const giza_task_row_t *row = &app->rows.items[index];
        const giza_task_t *task = row->task;
        snprintf(app->cellbuf[0], sizeof(app->cellbuf[0]), "%s", task->id);
        snprintf(app->cellbuf[1], sizeof(app->cellbuf[1]), "%s",
                 giza_task_state_to_str(task->state));
        snprintf(app->cellbuf[2], sizeof(app->cellbuf[2]), "%s",
                 row->project != NULL && row->project->slug != NULL
                     ? row->project->slug : "-");
        snprintf(app->cellbuf[3], sizeof(app->cellbuf[3]), "%s",
                 task->due != NULL ? task->due : "-");
        snprintf(app->cellbuf[4], sizeof(app->cellbuf[4]), "%s",
                 task->title != NULL ? task->title : "");
        for (int i = 0; i < 5; i++) out->cells[i] = app->cellbuf[i];
        if (row->overdue) out->role = TAM_TUI_ROLE_WARNING;
        else if (row->due_today) out->role = TAM_TUI_ROLE_ACCENT;
        else if (row->stale) out->role = TAM_TUI_ROLE_DIM;
    }
}

static size_t detail_count(void *ctx)
{
    return ((giza_tui_app_t *)ctx)->lines_len;
}

static void detail_line(void *ctx, size_t index, tam_tui_line_t *out)
{
    giza_tui_app_t *app = (giza_tui_app_t *)ctx;
    out->text = app->lines[index];
    out->len = TAM_TUI_NUL;
    out->role = app->line_roles[index];
}

int giza_tui_app_draw(giza_tui_app_t *app, tam_tui_t *tui)
{
    tam_tui_rect_t body, tab_area, list_area;
    char context[512];

    tam_tui_frame_begin(tui);
    tam_tui_title(tui, "tam-giza", app->ws_path);
    body = tam_tui_body(tui);
    tab_area = body;
    tab_area.rows = body.rows > 0 ? 1 : 0;
    tam_tui_tabs(tui, tab_area, TAB_NAMES, TAB_COUNT, (size_t)app->tab);
    list_area.row = body.row + (body.rows > 0 ? 1 : 0);
    list_area.col = body.col;
    list_area.cols = body.cols;
    list_area.rows = body.rows > 0 ? body.rows - 1 : 0;
    if (app->detail) {
        const tam_tui_view_model_t model = {detail_count, detail_line, app};
        tam_tui_view_draw(tui, list_area, &app->view, &model);
    } else {
        tam_tui_list_model_t model;
        memset(&model, 0, sizeof(model));
        model.count = list_count;
        model.row = list_row;
        model.ctx = app;
        if (app->tab == TAB_PROJECTS) {
            model.columns = project_columns;
            model.ncolumns = 6;
        } else {
            model.columns = task_columns;
            model.ncolumns = 5;
        }
        tam_tui_list_draw(tui, list_area, &app->list, &model, true);
        if (row_count(app) == 0 && list_area.rows > 2) {
            tam_tui_put(tui, list_area, 2, 0,
                        app->tab == 6 && app->search_text != NULL
                            ? "No tasks match the search."
                            : "No tasks in this view.",
                        TAM_TUI_NUL, TAM_TUI_ROLE_DIM);
        }
    }
    if (app->message[0] != '\0') {
        snprintf(context, sizeof(context), "%s", app->message);
    } else if (app->project_filter != NULL) {
        snprintf(context, sizeof(context), "project: %s (Esc clears) · %s",
                 app->project_filter, TAB_NAMES[app->tab]);
    } else {
        snprintf(context, sizeof(context), "%s · %zu · %s",
                 TAB_NAMES[app->tab], row_count(app), app->today);
    }
    {
        const tam_tui_status_t st = {
            .left = context,
            .left_role = app->message[0] != '\0' ? TAM_TUI_ROLE_ACCENT : 0,
            .hints = tam_tui_hints(tui),
            .version = TAM_GIZA_VERSION,
            .name = "tam-giza",
        };
        tam_tui_status(tui, &st);
    }
    return tam_tui_frame_end(tui) < 0 ? -1 : 0;
}

static void switch_tab(giza_tui_app_t *app, int tab)
{
    if (tab == app->tab) return;
    app->tab = tab;
    app->detail = false;
    detail_lines_free(app);
    app->message[0] = '\0';
    refresh(app);
}

static void back_out(giza_tui_app_t *app)
{
    if (app->detail) {
        app->detail = false;
        detail_lines_free(app);
    } else if (app->project_filter != NULL) {
        free(app->project_filter);
        app->project_filter = NULL;
        refresh(app);
        set_message(app, "project filter cleared");
    }
}

static void open_selected(giza_tui_app_t *app)
{
    if (app->detail) {
        app->detail = false;
        detail_lines_free(app);
        return;
    }
    if (app->tab == TAB_PROJECTS) {
        const giza_project_t *project =
            app->list.current < app->projects.len
                ? app->projects.items[app->list.current].project : NULL;
        if (project == NULL) {
            set_message(app, "no project selected");
            return;
        }
        free(app->project_filter);
        app->project_filter = xstrdup(project->slug != NULL
                                          ? project->slug : project->id);
        app->tab = 1;
        refresh(app);
        set_message(app, "showing project %s (Esc clears)",
                    app->project_filter);
        return;
    }
    if (selected_task(app) == NULL) {
        set_message(app, "no task selected");
        return;
    }
    detail_build(app);
}

static void start_search(giza_tui_app_t *app, tam_tui_t *tui)
{
    app->prompt = PROMPT_SEARCH;
    if (open_prompt(tui, "Search", app->search_text, "Search") < 0) {
        app->prompt = PROMPT_NONE;
        set_message(app, "cannot open prompt");
    }
}

static void handle_submit(giza_tui_app_t *app, tam_tui_t *tui,
                          const char *text)
{
    prompt_kind_t kind = app->prompt;
    char *copy = xstrdup(text != NULL ? text : "");

    if (copy == NULL) {
        edit_abandon(app);
        set_message(app, "out of memory");
        return;
    }
    switch (kind) {
    case PROMPT_NEW:
        app->prompt = PROMPT_NONE;
        finish_new(app, copy);
        break;
    case PROMPT_SEARCH:
        app->prompt = PROMPT_NONE;
        free(app->search_text);
        app->search_text = copy[0] != '\0' ? copy : NULL;
        if (copy[0] == '\0') free(copy);
        copy = NULL;
        app->tab = 6;
        app->detail = false;
        detail_lines_free(app);
        refresh(app);
        break;
    case PROMPT_RESUME:
        finish_resume(app, tui, copy);
        break;
    case PROMPT_EDIT_STATE:
        free(app->edit.state); app->edit.state = copy; copy = NULL;
        edit_advance(app, tui, kind);
        break;
    case PROMPT_EDIT_PROJECT:
        free(app->edit.project); app->edit.project = copy; copy = NULL;
        edit_advance(app, tui, kind);
        break;
    case PROMPT_EDIT_PRIORITY:
        free(app->edit.priority); app->edit.priority = copy; copy = NULL;
        edit_advance(app, tui, kind);
        break;
    case PROMPT_EDIT_SCHEDULED:
        free(app->edit.scheduled); app->edit.scheduled = copy; copy = NULL;
        edit_advance(app, tui, kind);
        break;
    case PROMPT_EDIT_DUE:
        free(app->edit.due); app->edit.due = copy; copy = NULL;
        edit_advance(app, tui, kind);
        break;
    case PROMPT_EDIT_WAIT_UNTIL:
        free(app->edit.wait_until); app->edit.wait_until = copy; copy = NULL;
        edit_advance(app, tui, kind);
        break;
    case PROMPT_EDIT_WAITING_ON:
        free(app->edit.waiting_on); app->edit.waiting_on = copy; copy = NULL;
        edit_advance(app, tui, kind);
        break;
    case PROMPT_EDIT_RESUME:
        free(app->edit.resume); app->edit.resume = copy; copy = NULL;
        edit_advance(app, tui, kind);
        break;
    case PROMPT_EDIT_TAGS:
        free(app->edit.tags); app->edit.tags = copy; copy = NULL;
        edit_advance(app, tui, kind);
        break;
    default:
        app->prompt = PROMPT_NONE;
        break;
    }
    free(copy);
}

static void handle_action(giza_tui_app_t *app, tam_tui_t *tui,
                          const char *id, bool clicked)
{
    (void)clicked;
    /* Guide, commands and quit work over prompts too, as in
     * tam-view; everything else waits until nothing is in front. */
    if (strcmp(id, "guidance") == 0) {
        (void)tam_tui_help(tui);
        return;
    }
    if (strcmp(id, "execute") == 0) {
        (void)tam_tui_menu(tui, true);
        return;
    }
    if (strcmp(id, "quit") == 0) {
        app->quit = true;
        return;
    }
    if (app->prompt != PROMPT_NONE || app->confirm != CONFIRM_NONE)
        return;

    if (app->detail) {
        if (tam_tui_view_action(&app->view, app->lines_len, id)) return;
    } else if (tam_tui_list_action(&app->list, row_count(app), id)) {
        free(app->selected_id);
        app->selected_id = selected_task(app) != NULL
            ? xstrdup(selected_task(app)->id) : NULL;
        return;
    }

    if (strcmp(id, "cancel") == 0) {
        back_out(app);
    } else if (strcmp(id, "pause") == 0) {
        if (app->tty != NULL) {
            (void)tam_tty_job_stop(app->tty);
            tam_tui_invalidate(tui);
        } else {
            set_message(app, "pause needs a real terminal");
        }
    } else if (strcmp(id, "open") == 0) {
        open_selected(app);
    } else if (strcmp(id, "next-pane") == 0 ||
               strcmp(id, "previous-pane") == 0) {
        if (app->detail) back_out(app);
        else open_selected(app);
    } else if (strcmp(id, "next-tab") == 0) {
        switch_tab(app, (app->tab + 1) % TAB_COUNT);
    } else if (strcmp(id, "previous-tab") == 0) {
        switch_tab(app, (app->tab + TAB_COUNT - 1) % TAB_COUNT);
    } else if (strncmp(id, "tab-", 4) == 0) {
        int n = atoi(id + 4);
        if (n >= 1 && n <= TAB_COUNT) switch_tab(app, n - 1);
    } else if (strcmp(id, "find") == 0) {
        if (!app->detail) start_search(app, tui);
    } else if (strcmp(id, "new") == 0) {
        start_new(app, tui);
    } else if (strcmp(id, "edit") == 0) {
        start_edit(app, tui);
    } else if (strcmp(id, "done") == 0) {
        do_done(app, tui);
    } else if (strcmp(id, "cancel-task") == 0) {
        giza_task_t *task = selected_task(app);
        if (!editable(app, task, "cancel task")) return;
        free(app->pending_id);
        app->pending_id = xstrdup(task->id);
        app->confirm = CONFIRM_CANCEL_TASK;
        {
            char question[300];
            snprintf(question, sizeof(question), "Cancel task '%s'?",
                     task->title != NULL ? task->title : task->id);
            tam_tui_confirm(tui, question, false);
        }
    } else if (strcmp(id, "resume-note") == 0) {
        if (app->detail) {
            app->detail = false;
            detail_lines_free(app);
        }
        start_resume(app, tui);
    } else if (strcmp(id, "edit-body") == 0) {
        edit_body(app, tui);
    } else if (strcmp(id, "reload") == 0) {
        reload_workspace(app);
    }
    /* mark, find-next/previous, left/right in list mode and other
     * shared ids need no tam-giza behaviour in 0.1.2. */
}

int giza_tui_app_event(giza_tui_app_t *app, tam_tui_t *tui,
                       const tam_tui_event_t *event)
{
    if (app == NULL || tui == NULL || event == NULL) return -1;
    switch (event->type) {
    case TAM_TUI_EVENT_ACTION:
        if (event->action != NULL)
            handle_action(app, tui, event->action, event->clicked);
        break;
    case TAM_TUI_EVENT_SUBMIT:
        handle_submit(app, tui, event->text);
        break;
    case TAM_TUI_EVENT_ANSWER:
        if (app->confirm != CONFIRM_NONE)
            answer_confirm(app, tui, event->yes);
        break;
    case TAM_TUI_EVENT_CANCEL:
        if (app->prompt != PROMPT_NONE) {
            prompt_kind_t kind = app->prompt;
            edit_abandon(app);
            if (kind >= PROMPT_EDIT_STATE)
                set_message(app, "edit cancelled; nothing applied");
            else if (kind == PROMPT_NEW)
                set_message(app, "new task cancelled");
        } else if (app->confirm != CONFIRM_NONE) {
            answer_confirm(app, tui, false);
        } else {
            back_out(app);
        }
        break;
    case TAM_TUI_EVENT_TAB:
        if (event->index < TAB_COUNT)
            switch_tab(app, (int)event->index);
        break;
    case TAM_TUI_EVENT_FOCUS:
        if (!app->detail && event->target == &app->list &&
            event->index < row_count(app)) {
            tam_tui_list_set(&app->list, row_count(app), event->index);
            free(app->selected_id);
            app->selected_id = selected_task(app) != NULL
                ? xstrdup(selected_task(app)->id) : NULL;
        }
        break;
    case TAM_TUI_EVENT_SCROLL:
        if (!app->detail && event->target == &app->list) {
            /* The library already scrolled the list; resync selection. */
            free(app->selected_id);
            app->selected_id = selected_task(app) != NULL
                ? xstrdup(selected_task(app)->id) : NULL;
        }
        break;
    default:
        break;
    }
    return 0;
}

int giza_tui_app_input(giza_tui_app_t *app, tam_tui_t *tui,
                       const void *bytes, size_t len)
{
    const char *p = (const char *)bytes;
    size_t left = len;

    if (app == NULL || tui == NULL) return -1;
    while (left > 0) {
        int took = tam_tui_feed(tui, p, left);
        tam_tui_event_t event;
        if (took < 0) return -1;
        if (took == 0) break;
        p += (size_t)took;
        left -= (size_t)took;
        while (tam_tui_next(tui, &event) == 1) {
            if (giza_tui_app_event(app, tui, &event) < 0) return -1;
            if (app->quit) return 0;
        }
    }
    return 0;
}

int giza_tui_main(const char *workspace, const char *today)
{
    char errbuf[512] = "";
    giza_tui_app_t *app;
    tam_tty_t tty;
    tam_tui_t *tui = NULL;
    int keys_fd = -1;
    int rc = 1;
    char input[4096];

    app = giza_tui_app_open(workspace, today, errbuf, sizeof(errbuf));
    if (app == NULL) {
        fprintf(stderr, "tam-giza: %s\n",
                errbuf[0] != '\0' ? errbuf : "cannot open workspace");
        return 1;
    }
    memset(&tty, 0, sizeof(tty));
    if (tam_tty_open(&tty, STDIN_FILENO, STDOUT_FILENO) < 0 ||
        !tty.interactive) {
        fprintf(stderr, "tam-giza: --tui needs a terminal\n");
        if (tty.in_fd >= 0 || tty.out_fd >= 0) tam_tty_close(&tty);
        giza_tui_app_free(app);
        return 1;
    }
    /* Job control belongs to the shell (as in tam-view): a
     * background process must stop before touching the terminal. */
    for (;;) {
        pid_t foreground = tcgetpgrp(STDIN_FILENO);
        if (foreground == getpgrp()) break;
        if (foreground < 0 || raise(SIGTTIN) != 0) {
            tam_tty_close(&tty);
            giza_tui_app_free(app);
            return 1;
        }
    }
    {
        const tam_tui_options_t options = {.tty = &tty};
        tui = tam_tui_open(&options);
    }
    if (tui == NULL) {
        fprintf(stderr, "tam-giza: cannot open terminal: %s\n",
                strerror(errno));
        tam_tty_close(&tty);
        giza_tui_app_free(app);
        return 1;
    }
    /* tam_tui_close also closes the tty from here on. */
    giza_tui_app_attach(app, tui, &tty);
    keys_fd = tam_tui_keys_watch(giza_tui_app_actions(app));
    if (keys_fd >= 0) tam_tty_watch_fd(&tty, keys_fd);
    (void)tam_tty_watch_resize(&tty);

    if (giza_tui_app_draw(app, tui) == 0) {
        rc = 0;
        while (!giza_tui_app_quit(app)) {
            int timeout = tam_tui_waiting(tui) ? 50 : -1;
            int n = tam_tty_read(&tty, input, sizeof(input), timeout);
            if (n == TAM_TTY_RESIZED) {
                (void)tam_tui_resize(tui, tty.rows, tty.cols);
            } else if (n == TAM_TTY_WOKEN) {
                if (keys_fd >= 0 &&
                    tam_tui_keys_signaled(giza_tui_app_actions(app),
                                          keys_fd)) {
                    char kerr[256] = "";
                    if (tam_tui_actions_reload(giza_tui_app_actions(app),
                                               kerr, sizeof(kerr)) == 0)
                        giza_tui_app_message(app, "keys reloaded");
                    else
                        giza_tui_app_message(app,
                            kerr[0] != '\0' ? kerr : "keys reload failed");
                }
            } else if (n == TAM_TTY_EOF) {
                break;
            } else if (n > 0) {
                if (giza_tui_app_input(app, tui, input, (size_t)n) < 0) {
                    rc = 1;
                    break;
                }
            } else if (n == 0) {
                tam_tui_event_t event;
                int got = tam_tui_timeout(tui, &event);
                if (got < 0) { rc = 1; break; }
                if (got > 0 &&
                    giza_tui_app_event(app, tui, &event) < 0) {
                    rc = 1;
                    break;
                }
            } else if (errno != EINTR) {
                rc = 1;
                break;
            }
            if (giza_tui_app_draw(app, tui) < 0) {
                rc = 1;
                break;
            }
        }
    }
    if (keys_fd >= 0) close(keys_fd);
    tam_tui_close(tui);
    giza_tui_app_free(app);
    return rc;
}






