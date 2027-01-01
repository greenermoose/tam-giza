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
#include "giza_presenter.h"
#include "giza_query.h"
#include "giza_store.h"
#include "giza_tui.h"

#ifndef TAM_GIZA_VERSION
#define TAM_GIZA_VERSION "0.2.0"
#endif

#define TAB_COUNT    GIZA_TAB_COUNT
#define TAB_NAMES    GIZA_TAB_NAMES
#define TAB_PROJECTS GIZA_TAB_PROJECTS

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
    PROMPT_EDIT_TAGS,
    PROMPT_EDIT_MILESTONE,
    PROMPT_EDIT_REPEAT
} prompt_kind_t;

typedef enum {
    CONFIRM_NONE = 0,
    CONFIRM_CANCEL_TASK,
    CONFIRM_CONFLICT
} confirm_kind_t;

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
    giza_ui_edit_fields_t edit;

    /* Detail view lines, rebuilt when the shown task changes. */
    giza_ui_detail_lines_t detail_lines;

    /* Row scratch, valid until the next row call. */
    char               cellbuf[6][192];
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

static int tui_role_of(giza_ui_role_t role)
{
    switch (role) {
    case GIZA_UI_ROLE_TITLE:   return TAM_TUI_ROLE_TITLE;
    case GIZA_UI_ROLE_DIM:     return TAM_TUI_ROLE_DIM;
    case GIZA_UI_ROLE_ACCENT:  return TAM_TUI_ROLE_ACCENT;
    case GIZA_UI_ROLE_WARNING: return TAM_TUI_ROLE_WARNING;
    default:                   return 0;
    }
}

int giza_tui_print_binds(FILE *out)
{
    return giza_ui_print_binds(out);
}

static void refresh(giza_tui_app_t *app);

static void detail_lines_free(giza_tui_app_t *app)
{
    giza_ui_detail_free(&app->detail_lines);
    memset(&app->view, 0, sizeof(app->view));
}

static void edit_abandon(giza_tui_app_t *app)
{
    giza_ui_edit_free(&app->edit);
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
    app->actions = giza_ui_build_actions(keyerr, sizeof(keyerr));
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
    tam_tui_guide_context(tui, "Your tasks",
        "Add a task, edit it, and mark it done. Find searches the list.");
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
        giza_query_filter_t filter;
        memset(&filter, 0, sizeof(filter));
        filter.today = app->today;
        filter.project_ref = app->project_filter;
        filter.search = app->tab == GIZA_TAB_SEARCH ? app->search_text : NULL;
        filter.stale_days = -1;
        if (giza_query_tasks(&app->ws, giza_ui_view_for_tab(app->tab),
                             &filter, &app->rows) != GIZA_OK) {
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

/* Advisory WIP warning text moved to giza_presenter.c. */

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
    char warn[160] = "";
    bool has_warn = giza_ui_wip_warning(&app->ws, project, warn, sizeof(warn));
    refresh(app);
    if (has_warn)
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
    return giza_ui_task_project(&app->ws, task);
}

static bool editable(giza_tui_app_t *app, giza_task_t *task,
                     const char *what)
{
    char err[256];
    if (!giza_ui_task_editable(task, what, err, sizeof(err))) {
        set_message(app, "%s", err);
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

static void start_edit(giza_tui_app_t *app, tam_tui_t *tui)
{
    giza_task_t *task = selected_task(app);

    if (!editable(app, task, "edit")) return;
    giza_ui_edit_free(&app->edit);
    if (!giza_ui_edit_seed(&app->ws, task, &app->edit)) {
        set_message(app, "edit failed: out of memory");
        return;
    }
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
    char err[256];
    char done[256];
    char successor_id[32] = "";
    giza_project_t *own_project;

    if (!giza_ui_apply_edit_ex(&app->ws, task, &app->edit, err, sizeof(err),
                               successor_id)) {
        set_message(app, "%s", err);
        return;
    }
    /* Spawning a successor may have reallocated ws->tasks. */
    task = app->pending_id != NULL
        ? giza_workspace_find_task(&app->ws, app->pending_id) : NULL;
    if (task == NULL) {
        set_message(app, "edit failed: task not found");
        return;
    }
    own_project = task_project(app, task);
    if (successor_id[0] != '\0')
        snprintf(done, sizeof(done), "%s updated; successor %s",
                 task->id, successor_id);
    else
        snprintf(done, sizeof(done), "%s updated", task->id);
    /* Successor first (B2): a failed successor save keeps the
     * original unsaved and reports the failure instead of success. */
    {
        bool succ_saved = true;

        if (successor_id[0] != '\0') {
            giza_task_t *succ =
                giza_workspace_find_task(&app->ws, successor_id);

            if (succ == NULL) {
                set_message(app, "save failed: successor not found");
                succ_saved = false;
            } else if (save_task(app, tui, succ) != 0) {
                succ_saved = false;
            }
        }
        if (succ_saved && save_task(app, tui, task) == 0)
            saved(app, done, own_project);
    }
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
    giza_ui_edit_fields_t *f = &app->edit;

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
        prompt_or_abandon(app, tui, PROMPT_EDIT_MILESTONE,
                          "Milestone ID (blank: none)", f->milestone);
        break;
    case PROMPT_EDIT_MILESTONE:
        prompt_or_abandon(app, tui, PROMPT_EDIT_REPEAT,
                          "Repeat rule e.g. fixed 1mo (blank: none)",
                          f->repeat);
        break;
    case PROMPT_EDIT_REPEAT:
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
    char tid[32];
    char successor_id[32] = "";
    char done[512];
    size_t pos;

    if (!editable(app, task, "done")) return;
    snprintf(tid, sizeof(tid), "%s", task->id);
    if (giza_now_utc(now) != GIZA_OK) {
        set_message(app, "cannot complete %s", tid);
        return;
    }
    memset(&unblocked, 0, sizeof(unblocked));
    (void)giza_find_unblocked_by(&app->ws, tid, app->today, &unblocked);
    if (giza_task_complete_with_recurrence(&app->ws, task, now, app->today,
                                           successor_id) != GIZA_OK) {
        giza_str_list_free(&unblocked);
        set_message(app, "cannot complete %s", tid);
        return;
    }
    /* Spawning a successor may have reallocated ws->tasks. */
    task = giza_workspace_find_task(&app->ws, tid);
    if (task == NULL) {
        giza_str_list_free(&unblocked);
        set_message(app, "cannot complete %s", tid);
        return;
    }
    task->dirty = true;
    pos = (size_t)snprintf(done, sizeof(done), "%s -> done", task->id);
    if (successor_id[0] != '\0' && pos < sizeof(done) - 1) {
        int n = snprintf(done + pos, sizeof(done) - pos, "; successor %s",
                         successor_id);
        if (n > 0) pos += (size_t)n;
    }
    for (size_t i = 0; i < unblocked.len && pos < sizeof(done) - 1; i++) {
        int n = snprintf(done + pos, sizeof(done) - pos, "%s%s",
                         i == 0 ? "; unblocked: " : ", ",
                         unblocked.items[i]);
        if (n > 0) pos += (size_t)n;
    }
    giza_str_list_free(&unblocked);
    {
        giza_project_t *project = task_project(app, task);
        bool succ_saved = true;

        if (successor_id[0] != '\0') {
            giza_task_t *succ =
                giza_workspace_find_task(&app->ws, successor_id);

            if (succ == NULL) {
                set_message(app, "save failed: successor not found");
                succ_saved = false;
            } else if (save_task(app, tui, succ) != 0) {
                succ_saved = false;
            }
        }
        if (succ_saved && save_task(app, tui, task) == 0)
            saved(app, done, project);
    }
}

static void do_time_start(giza_tui_app_t *app)
{
    giza_task_t *task = selected_task(app);
    const giza_time_entry_t *running;
    giza_time_entry_t *entry = NULL;
    char now[21];
    char msg[256];
    giza_project_t *project;
    giza_err_t err;

    if (task == NULL) {
        set_message(app, "no task selected");
        return;
    }
    running = giza_time_running_const(&app->ws);
    if (running != NULL) {
        set_message(app, "timer already running: %s (stop it first)",
                    running->id);
        return;
    }
    if (giza_now_utc(now) != GIZA_OK) {
        set_message(app, "cannot read current time");
        return;
    }
    project = task_project(app, task);
    err = giza_time_start(&app->ws, task->id,
                          project != NULL ? project->id : NULL, now,
                          task->billable, NULL, &entry);
    if (err != GIZA_OK || entry == NULL) {
        set_message(app, "cannot start timer: %s", giza_err_str(err));
        return;
    }
    snprintf(msg, sizeof(msg), "%s started %s", entry->id, entry->start);
    err = giza_save_time_entries(&app->ws);
    if (err != GIZA_OK) {
        set_message(app, "save failed: %s", giza_err_str(err));
        return;
    }
    saved(app, msg, project);
}

static void do_time_stop(giza_tui_app_t *app)
{
    const giza_time_entry_t *running = giza_time_running_const(&app->ws);
    giza_time_entry_t *entry = NULL;
    char now[21];
    char msg[256];
    char dur[32];
    giza_err_t err;

    if (running == NULL) {
        set_message(app, "no timer running");
        return;
    }
    if (giza_now_utc(now) != GIZA_OK) {
        set_message(app, "cannot read current time");
        return;
    }
    err = giza_time_stop(&app->ws, NULL, now, &entry);
    if (err != GIZA_OK || entry == NULL) {
        set_message(app, "cannot stop timer: %s", giza_err_str(err));
        return;
    }
    giza_time_format_duration(giza_time_entry_seconds(entry, NULL), dur,
                              sizeof(dur));
    snprintf(msg, sizeof(msg), "%s stopped %s (%s)", entry->id, entry->end,
             dur);
    err = giza_save_time_entries(&app->ws);
    if (err != GIZA_OK) {
        set_message(app, "save failed: %s", giza_err_str(err));
        return;
    }
    saved(app, msg, NULL);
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

/* Build the detail/notes lines for the selected task. */
static void detail_build(giza_tui_app_t *app)
{
    const giza_task_row_t *row = app->rows.len > app->list.current
        ? &app->rows.items[app->list.current] : NULL;

    detail_lines_free(app);
    if (row == NULL || row->task == NULL) {
        app->detail = false;
        return;
    }
    giza_ui_detail_build(&app->ws, row, app->today, &app->detail_lines);
    app->detail = true;
}

static size_t list_count(void *ctx)
{
    return row_count((giza_tui_app_t *)ctx);
}

static void list_row(void *ctx, size_t index, tam_tui_row_t *out)
{
    giza_tui_app_t *app = (giza_tui_app_t *)ctx;
    giza_ui_role_t role = GIZA_UI_ROLE_NORMAL;

    if (app->tab == TAB_PROJECTS) {
        giza_ui_project_cells(&app->projects.items[index],
                              app->cellbuf, &role);
        for (int i = 0; i < 6; i++) out->cells[i] = app->cellbuf[i];
        out->role = tui_role_of(role);
        return;
    }
    giza_ui_task_cells(&app->rows.items[index], app->cellbuf, &role);
    for (int i = 0; i < 5; i++) out->cells[i] = app->cellbuf[i];
    out->role = tui_role_of(role);
}

static size_t detail_count(void *ctx)
{
    return ((giza_tui_app_t *)ctx)->detail_lines.len;
}

static void detail_line(void *ctx, size_t index, tam_tui_line_t *out)
{
    giza_tui_app_t *app = (giza_tui_app_t *)ctx;
    out->text = app->detail_lines.lines[index];
    out->len = TAM_TUI_NUL;
    out->role = tui_role_of(app->detail_lines.roles[index]);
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
    case PROMPT_EDIT_MILESTONE:
        free(app->edit.milestone); app->edit.milestone = copy; copy = NULL;
        edit_advance(app, tui, kind);
        break;
    case PROMPT_EDIT_REPEAT:
        free(app->edit.repeat); app->edit.repeat = copy; copy = NULL;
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
        if (tam_tui_view_action(&app->view, app->detail_lines.len, id)) return;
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
    } else if (strcmp(id, "time-start") == 0) {
        do_time_start(app);
    } else if (strcmp(id, "time-stop") == 0) {
        do_time_stop(app);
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






