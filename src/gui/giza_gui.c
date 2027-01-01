/* Window mode (--gui) for tam-giza: tam-atom front end over src/core/
 * and the shared src/ui/giza_presenter.{h,c} layer (plans/P03-window-mode.md).
 *
 * Uses atom_win_header_add, atom_rows_add, atom_find_bar_add,
 * atom_status_add, atom_dialog_add, atom_confirm, atom_commands_open,
 * and tam_watch for zero-poll live external-change detection. */

#include "giza_gui.h"

#include <dirent.h>
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atom/bars.h>
#include <atom/evdev.h>
#include <atom/keys.h>
#include <atom/loop.h>
#include <atom/rows.h>
#include <atom/ui.h>
#include <tam.h>
#include <tam_watch.h>

#include "giza_format.h"
#include "giza_model.h"
#include "giza_presenter.h"
#include "giza_query.h"
#include "giza_store.h"

#ifndef TAM_GIZA_VERSION
#define TAM_GIZA_VERSION "0.2.0"
#endif

#define GUI_APP_ID        "org.tamlinux.Giza"
#define GUI_WIDTH         960
#define GUI_HEIGHT        680
#define WATCH_DEBOUNCE_MS 200
#define WATCH_FALLBACK_MS 500
#define COMMANDS_MAX      64
#define GIZA_MAX_SNAP_BYTES (4u * 1024u * 1024u)

typedef struct {
    char    *rel_path;
    off_t    size;
    time_t   mtime_sec;
    long     mtime_nsec;
    uint64_t hash;
} snap_entry_t;

typedef struct {
    snap_entry_t *items;
    size_t        len;
} ws_snapshot_t;

typedef enum {
    MODAL_NONE = 0,
    MODAL_NEW,
    MODAL_EDIT,
    MODAL_RESUME,
    MODAL_BODY,
    MODAL_GUIDE,
    MODAL_CONFIRM_CANCEL,
    MODAL_CONFIRM_CONFLICT
} modal_kind_t;

typedef struct {
    atom_widget *body;
    atom_widget *err_label;
    atom_widget *entry_title;   /* MODAL_NEW */
    atom_widget *entry_resume;  /* MODAL_RESUME */
    atom_widget *text_body;     /* MODAL_BODY */
    /* MODAL_EDIT entries */
    atom_widget *e_state;
    atom_widget *e_project;
    atom_widget *e_priority;
    atom_widget *e_scheduled;
    atom_widget *e_due;
    atom_widget *e_wait_until;
    atom_widget *e_waiting_on;
    atom_widget *e_resume;
    atom_widget *e_tags;
    atom_widget *e_milestone;
    atom_widget *e_repeat;
    bool         validated;
} modal_widgets_t;

struct giza_gui_app {
    char                  *ws_path;
    char                   ws_name[128];
    char                   today[11];
    giza_workspace_t       ws;
    tam_tui_actions_t     *actions;
    tam_tui_press_t        press;
    bool                   quit;
    bool                   in_display_loop;
    bool                   closed;

    int                    tab;
    bool                   detail;
    size_t                 current;
    giza_query_result_t    rows_data;
    giza_project_list_t    projects;
    giza_ui_detail_lines_t detail_lines;
    char                  *selected_id;
    char                  *project_filter;
    char                  *search_text;
    char                   message[512];
    char                   hints[256];
    char                   cellbuf[6][192];

    /* Conflict / modal state. */
    modal_kind_t           modal;
    modal_widgets_t        mw;
    char                  *pending_id;
    char                  *pending_successor;
    bool                   conflict_pending;
    bool                   external_conflict_note;
    giza_ui_edit_fields_t  staged_edit;
    char                  *staged_text;

    /* Widgets. */
    atom_widget           *win;
    atom_widget           *header;
    atom_widget           *tab_btns[GIZA_TAB_COUNT];
    atom_widget           *rows;
    atom_widget           *detail_scroller;
    atom_widget           *detail_box;
    atom_widget           *find_bar;
    atom_widget           *status;

    /* Watchers. */
    bool                   watch_enabled;
    tam_watch_t           *watch;
    int                   *watch_ids;
    size_t                 watch_ids_len;
    bool                   watch_fallback;
    int                    debounce_timer;
    int                    fallback_timer;
    int                    keys_fd;
    ws_snapshot_t          snap;
};

static const struct atom_rows_column task_cols[5] = {
    {.title = "ID",      .sample = "t-20261230-0001", .weight = 0, .drop = 2},
    {.title = "State",   .sample = "waiting",         .weight = 0, .drop = 1},
    {.title = "Project", .sample = "harbor-roasters", .weight = 0, .drop = 1},
    {.title = "Due",     .sample = "2026-12-31",      .weight = 0, .drop = 0},
    {.title = "Task",    .sample = "Follow up with client", .weight = 1, .drop = 0},
};

static const struct atom_rows_column project_cols[6] = {
    {.title = "Project", .sample = "harbor-roasters", .weight = 0, .drop = 2},
    {.title = "Status",  .sample = "archived",        .weight = 0, .drop = 1},
    {.title = "Open",    .sample = "999",             .weight = 0, .drop = 0, .right = true},
    {.title = "Doing",   .sample = "999",             .weight = 0, .drop = 0, .right = true},
    {.title = "Wait",    .sample = "999",             .weight = 0, .drop = 0, .right = true},
    {.title = "Name",    .sample = "Harbor Roasters", .weight = 1, .drop = 0},
};

static char *xstrdup(const char *s)
{
    return s != NULL ? strdup(s) : NULL;
}

static void set_message(giza_gui_app_t *app, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(app->message, sizeof(app->message), fmt, ap);
    va_end(ap);
}

static void update_chrome(giza_gui_app_t *app);
static void refresh(giza_gui_app_t *app);
static void open_conflict_confirm(giza_gui_app_t *app);
static void rebuild_watches(giza_gui_app_t *app);

/* ---- Snapshot helpers (matches giza_store.c filtering) ---- */

static bool is_stray_tmp_name(const char *name)
{
    return name != NULL && strstr(name, ".tmp.") != NULL;
}

static bool is_conflict_copy_name(const char *name)
{
    return name != NULL && strstr(name, ".conflict-") != NULL;
}

static bool has_md_suffix(const char *name)
{
    size_t len;
    if (name == NULL) return false;
    len = strlen(name);
    return len > 3 && strcmp(name + len - 3, ".md") == 0;
}

static int cmp_snap(const void *a, const void *b)
{
    const snap_entry_t *sa = a;
    const snap_entry_t *sb = b;
    return strcmp(sa->rel_path, sb->rel_path);
}

static void snap_free(ws_snapshot_t *snap)
{
    if (snap == NULL) return;
    for (size_t i = 0; i < snap->len; i++) free(snap->items[i].rel_path);
    free(snap->items);
    snap->items = NULL;
    snap->len = 0;
}

static bool hash_file(const char *path, uint64_t *hash_out,
                      off_t *size_out, time_t *sec_out, long *nsec_out)
{
    struct stat st;
    FILE *fp;
    unsigned char *buf = NULL;
    size_t cap;
    size_t nread;

    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) return false;
    if (st.st_size < 0 || (uint64_t)st.st_size > GIZA_MAX_SNAP_BYTES)
        return false;
    cap = (size_t)st.st_size;
    if (cap > 0) {
        buf = malloc(cap);
        if (buf == NULL) return false;
    }
    fp = fopen(path, "rb");
    if (fp == NULL) {
        free(buf);
        return false;
    }
    nread = cap > 0 ? fread(buf, 1, cap, fp) : 0;
    fclose(fp);
    if (cap > 0 && nread != cap) {
        free(buf);
        return false;
    }
    *hash_out = giza_hash64(buf, nread);
    *size_out = st.st_size;
    *sec_out = st.st_mtim.tv_sec;
    *nsec_out = st.st_mtim.tv_nsec;
    free(buf);
    return true;
}

static void snap_push_file(ws_snapshot_t *snap, const char *root,
                           const char *rel)
{
    char *full = tam_path_join(root, rel);
    snap_entry_t entry;
    snap_entry_t *next;

    if (full == NULL) return;
    memset(&entry, 0, sizeof(entry));
    if (!hash_file(full, &entry.hash, &entry.size,
                   &entry.mtime_sec, &entry.mtime_nsec)) {
        free(full);
        return;
    }
    free(full);
    entry.rel_path = xstrdup(rel);
    if (entry.rel_path == NULL) return;
    next = realloc(snap->items, (snap->len + 1) * sizeof(*next));
    if (next == NULL) {
        free(entry.rel_path);
        return;
    }
    snap->items = next;
    snap->items[snap->len++] = entry;
}

static void snap_scan_dir(ws_snapshot_t *snap, const char *root,
                          const char *rel_dir)
{
    char *dir_path = tam_path_join(root, rel_dir);
    DIR *dp;
    struct dirent *de;

    if (dir_path == NULL) return;
    dp = opendir(dir_path);
    if (dp == NULL) {
        free(dir_path);
        return;
    }
    while ((de = readdir(dp)) != NULL) {
        const char *name = de->d_name;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
        if (is_stray_tmp_name(name) || is_conflict_copy_name(name)) continue;
        if (!has_md_suffix(name)) continue;
        {
            char *rel = tam_path_join(rel_dir, name);
            if (rel != NULL) {
                snap_push_file(snap, root, rel);
                free(rel);
            }
        }
    }
    closedir(dp);
    free(dir_path);
}

static void snap_take(const char *root, ws_snapshot_t *out)
{
    char *arch_dir;
    DIR *dp;
    struct dirent *de;

    snap_free(out);
    if (root == NULL) return;
    snap_push_file(out, root, "giza.conf");
    snap_scan_dir(out, root, "projects");
    snap_scan_dir(out, root, "tasks");
    arch_dir = tam_path_join(root, "archive");
    if (arch_dir != NULL) {
        dp = opendir(arch_dir);
        if (dp != NULL) {
            while ((de = readdir(dp)) != NULL) {
                const char *name = de->d_name;
                if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
                {
                    char *rel = tam_path_join("archive", name);
                    if (rel != NULL) {
                        snap_scan_dir(out, root, rel);
                        free(rel);
                    }
                }
            }
            closedir(dp);
        }
        free(arch_dir);
    }
    if (out->len > 1)
        qsort(out->items, out->len, sizeof(*out->items), cmp_snap);
}

static bool snap_equals(const ws_snapshot_t *a, const ws_snapshot_t *b)
{
    if (a->len != b->len) return false;
    for (size_t i = 0; i < a->len; i++) {
        if (strcmp(a->items[i].rel_path, b->items[i].rel_path) != 0 ||
            a->items[i].hash != b->items[i].hash)
            return false;
    }
    return true;
}

static bool snap_file_changed(const ws_snapshot_t *old_s,
                              const ws_snapshot_t *new_s,
                              const char *rel_path)
{
    const snap_entry_t *eo = NULL;
    const snap_entry_t *en = NULL;

    for (size_t i = 0; i < old_s->len; i++) {
        if (strcmp(old_s->items[i].rel_path, rel_path) == 0) {
            eo = &old_s->items[i];
            break;
        }
    }
    for (size_t i = 0; i < new_s->len; i++) {
        if (strcmp(new_s->items[i].rel_path, rel_path) == 0) {
            en = &new_s->items[i];
            break;
        }
    }
    if (eo == NULL && en == NULL) return false;
    if (eo == NULL || en == NULL) return true;
    return eo->hash != en->hash;
}

/* ---- Helpers ---- */

static size_t row_count(const giza_gui_app_t *app)
{
    return app->tab == GIZA_TAB_PROJECTS ? app->projects.len
                                         : app->rows_data.len;
}

static giza_task_t *selected_task(giza_gui_app_t *app)
{
    if (app->tab == GIZA_TAB_PROJECTS || app->current >= app->rows_data.len)
        return NULL;
    return (giza_task_t *)app->rows_data.items[app->current].task;
}

static bool editing_modal_open(const giza_gui_app_t *app)
{
    return app->modal == MODAL_EDIT || app->modal == MODAL_RESUME ||
           app->modal == MODAL_BODY || app->conflict_pending;
}

static void make_hints(giza_gui_app_t *app)
{
    static const char *const ids[] = {
        "new", "edit", "done", "find", "guidance", "execute", "quit"
    };
    static const char *const names[] = {
        "New", "Edit", "Done", "Search", "Guide", "Commands", "Quit"
    };
    size_t pos = 0;
    app->hints[0] = '\0';
    for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); i++) {
        char key[32] = "";
        if (!tam_tui_actions_key(app->actions, "default", ids[i],
                                 key, sizeof(key)))
            continue;
        int n = snprintf(app->hints + pos, sizeof(app->hints) - pos,
                         "%s%s %s", pos > 0 ? "  " : "", key, names[i]);
        if (n > 0 && (size_t)n < sizeof(app->hints) - pos)
            pos += (size_t)n;
    }
}

static void clear_detail_widgets(giza_gui_app_t *app)
{
    /* Rebuild box children cleanly by recreating the inner box. */
    if (app->detail_box != NULL) {
        atom_del(app->detail_box);
        app->detail_box = NULL;
    }
    if (app->detail_scroller != NULL) {
        app->detail_box = atom_box_add(app->detail_scroller, ATOM_VERTICAL);
        if (app->detail_box != NULL) {
            atom_box_padding_set(app->detail_box, 12);
            atom_box_spacing_set(app->detail_box, 4);
            atom_expand(app->detail_box, 1, 0);
        }
    }
}

static void populate_detail(giza_gui_app_t *app)
{
    const giza_task_row_t *row = app->current < app->rows_data.len
        ? &app->rows_data.items[app->current] : NULL;

    giza_ui_detail_free(&app->detail_lines);
    clear_detail_widgets(app);
    if (row == NULL || row->task == NULL || app->detail_box == NULL) {
        app->detail = false;
        return;
    }
    giza_ui_detail_build(&app->ws, row, app->today, &app->detail_lines);
    for (size_t i = 0; i < app->detail_lines.len; i++) {
        const char *text = app->detail_lines.lines[i];
        atom_widget *lbl = atom_label_add(app->detail_box,
                                          text[0] != '\0' ? text : " ");
        if (lbl == NULL) continue;
        atom_label_wrap_set(lbl, true);
        switch (app->detail_lines.roles[i]) {
        case GIZA_UI_ROLE_TITLE:   atom_style(lbl, "title");  break;
        case GIZA_UI_ROLE_DIM:     atom_style(lbl, "muted");  break;
        case GIZA_UI_ROLE_ACCENT:  atom_style(lbl, "accent"); break;
        case GIZA_UI_ROLE_WARNING: atom_style(lbl, "danger"); break;
        default: break;
        }
    }
    app->detail = true;
}

static void sync_mode_visibility(giza_gui_app_t *app)
{
    if (app->rows == NULL || app->detail_scroller == NULL) return;
    atom_visible_set(app->rows, !app->detail);
    atom_visible_set(app->detail_scroller, app->detail);
    atom_rows_active_set(app->rows, !app->detail);
    if (app->detail) {
        atom_focus(app->detail_scroller);
    } else if (!atom_find_bar_is_open(app->find_bar) &&
               app->modal == MODAL_NONE) {
        atom_focus(app->rows);
    }
}

static void update_chrome(giza_gui_app_t *app)
{
    char subject[256];
    char left[512];
    char right[320];
    giza_wip_status_t wip = giza_query_wip(&app->ws);

    if (app->header != NULL) {
        if (app->project_filter != NULL)
            snprintf(subject, sizeof(subject), "%s — %s · %s",
                     app->ws_name, GIZA_TAB_NAMES[app->tab],
                     app->project_filter);
        else
            snprintf(subject, sizeof(subject), "%s — %s",
                     app->ws_name, GIZA_TAB_NAMES[app->tab]);
        atom_win_header_subject_set(app->header, subject);
    }
    for (int i = 0; i < GIZA_TAB_COUNT; i++) {
        if (app->tab_btns[i] != NULL)
            atom_style(app->tab_btns[i], i == app->tab ? "accent" : "flat");
    }
    if (app->message[0] != '\0') {
        snprintf(left, sizeof(left), "%s", app->message);
    } else if (app->project_filter != NULL) {
        snprintf(left, sizeof(left), "project: %s (Esc clears) · %s",
                 app->project_filter, GIZA_TAB_NAMES[app->tab]);
    } else {
        snprintf(left, sizeof(left), "%s · %zu · %s",
                 GIZA_TAB_NAMES[app->tab], row_count(app), app->today);
    }
    if (wip.limit > 0)
        snprintf(right, sizeof(right), "doing %zu/%d  %s",
                 wip.count, wip.limit, app->hints);
    else
        snprintf(right, sizeof(right), "doing %zu  %s",
                 wip.count, app->hints);
    if (app->status != NULL)
        atom_status_set(app->status, left, right);
}

static void refresh(giza_gui_app_t *app)
{
    char *want = xstrdup(app->selected_id);
    size_t index = 0;

    giza_query_result_free(&app->rows_data);
    giza_project_list_free(&app->projects);
    memset(&app->rows_data, 0, sizeof(app->rows_data));
    memset(&app->projects, 0, sizeof(app->projects));

    if (app->tab == GIZA_TAB_PROJECTS) {
        if (giza_query_projects(&app->ws, app->today, -1,
                                &app->projects) != GIZA_OK)
            set_message(app, "query failed");
        app->current = app->projects.len > 0 ? 0 : ATOM_ROWS_NONE;
        if (app->rows != NULL) {
            atom_rows_columns_set(app->rows, project_cols, 6);
            atom_rows_refresh(app->rows);
            atom_rows_current_set(app->rows, app->current, true);
            atom_rows_note_set(app->rows,
                               app->projects.len == 0 ? "No projects." : NULL,
                               false);
        }
    } else {
        giza_query_filter_t filter;
        memset(&filter, 0, sizeof(filter));
        filter.today = app->today;
        filter.project_ref = app->project_filter;
        filter.search = app->tab == GIZA_TAB_SEARCH ? app->search_text : NULL;
        filter.stale_days = -1;
        if (giza_query_tasks(&app->ws, giza_ui_view_for_tab(app->tab),
                             &filter, &app->rows_data) != GIZA_OK)
            set_message(app, "query failed");
        if (want != NULL) {
            for (size_t i = 0; i < app->rows_data.len; i++) {
                if (strcmp(app->rows_data.items[i].task->id, want) == 0) {
                    index = i;
                    break;
                }
            }
        }
        app->current = app->rows_data.len > 0 ? index : 0;
        free(app->selected_id);
        app->selected_id = app->rows_data.len > 0
            ? xstrdup(app->rows_data.items[app->current].task->id) : NULL;
        if (app->rows != NULL) {
            atom_rows_columns_set(app->rows, task_cols, 5);
            atom_rows_refresh(app->rows);
            atom_rows_current_set(app->rows,
                                  app->rows_data.len > 0 ? app->current
                                                         : ATOM_ROWS_NONE,
                                  true);
            if (app->rows_data.len == 0)
                atom_rows_note_set(app->rows,
                                   app->tab == GIZA_TAB_SEARCH &&
                                           app->search_text != NULL
                                       ? "No tasks match the search."
                                       : "No tasks in this view.",
                                   false);
            else
                atom_rows_note_set(app->rows, NULL, false);
        }
    }
    free(want);
    if (app->detail && app->rows_data.len > 0 && app->tab != GIZA_TAB_PROJECTS)
        populate_detail(app);
    else if (app->detail) {
        app->detail = false;
        giza_ui_detail_free(&app->detail_lines);
    }
    sync_mode_visibility(app);
    update_chrome(app);
}

static void record_saved_snapshot(giza_gui_app_t *app)
{
    snap_take(app->ws_path, &app->snap);
}

static bool reload_workspace_quiet(giza_gui_app_t *app, bool keep_detail,
                                   const char *ok_msg)
{
    giza_workspace_t fresh;
    giza_parse_err_t perr;
    giza_err_t err;
    bool was_detail = app->detail && keep_detail;

    giza_workspace_init(&fresh);
    memset(&perr, 0, sizeof(perr));
    err = giza_workspace_load(app->ws_path, &fresh, &perr);
    if (err != GIZA_OK) {
        set_message(app, "reload failed: %s",
                    perr.message[0] != '\0' ? perr.message
                                            : giza_err_str(err));
        giza_workspace_free(&fresh);
        update_chrome(app);
        return false;
    }
    giza_workspace_free(&app->ws);
    app->ws = fresh;
    app->detail = was_detail;
    if (!was_detail)
        giza_ui_detail_free(&app->detail_lines);
    record_saved_snapshot(app);
    if (app->watch_enabled)
        rebuild_watches(app);
    refresh(app);
    if (ok_msg != NULL) {
        set_message(app, "%s", ok_msg);
        update_chrome(app);
    }
    return true;
}

static void after_saved(giza_gui_app_t *app, const char *done_msg,
                        const giza_project_t *project)
{
    char warn[160] = "";
    bool has_warn = giza_ui_wip_warning(&app->ws, project, warn, sizeof(warn));
    record_saved_snapshot(app);
    refresh(app);
    if (has_warn)
        set_message(app, "%s. %s", done_msg, warn);
    else
        set_message(app, "%s", done_msg);
    update_chrome(app);
}

/* Save a task atomically. On conflict, marks conflict_pending and opens
 * the confirmation dialog (unless headless without a modal host).
 * Returns 0 saved, 1 conflict pending, -1 failed. */
static int save_task(giza_gui_app_t *app, giza_task_t *task)
{
    giza_err_t err = giza_save_task(&app->ws, task, false);

    if (err == GIZA_OK) {
        app->conflict_pending = false;
        app->external_conflict_note = false;
        return 0;
    }
    if (err == GIZA_ERR_CONFLICT) {
        free(app->pending_id);
        app->pending_id = xstrdup(task->id);
        app->conflict_pending = true;
        set_message(app, "Conflict: %s changed on disk", task->id);
        update_chrome(app);
        open_conflict_confirm(app);
        return 1;
    }
    if (err == GIZA_ERR_UNSUPPORTED_FORMAT)
        set_message(app, "%s uses a newer format; read-only", task->id);
    else
        set_message(app, "save failed: %s", giza_err_str(err));
    update_chrome(app);
    return -1;
}

/* ---- Conflict & cancel confirmations ---- */

static void resolve_conflict(giza_gui_app_t *app, bool save_copy)
{
    giza_task_t *task = app->pending_id != NULL
        ? giza_workspace_find_task(&app->ws, app->pending_id) : NULL;
    char *copy_path = NULL;

    app->modal = MODAL_NONE;
    app->conflict_pending = false;
    if (!save_copy) {
        free(app->pending_id);
        app->pending_id = NULL;
        set_message(app, "Conflict kept; local edits retained");
        update_chrome(app);
        sync_mode_visibility(app);
        return;
    }
    if (task == NULL) {
        free(app->pending_id);
        app->pending_id = NULL;
        set_message(app, "conflict copy failed: task not found");
        update_chrome(app);
        sync_mode_visibility(app);
        return;
    }
    if (giza_task_save_conflict_copy(&app->ws, task, &copy_path) != GIZA_OK) {
        free(copy_path);
        /* Keep edits in memory so the user can retry or inspect them. */
        app->conflict_pending = true;
        set_message(app, "conflict copy failed; local edits kept");
        update_chrome(app);
        sync_mode_visibility(app);
        return;
    }
    free(app->pending_id);
    app->pending_id = NULL;
    app->external_conflict_note = false;
    if (reload_workspace_quiet(app, false, NULL))
        set_message(app, "saved conflict copy %s and reloaded",
                    copy_path != NULL ? copy_path : "");
    else
        set_message(app, "saved conflict copy %s; reload failed",
                    copy_path != NULL ? copy_path : "");
    free(copy_path);
    update_chrome(app);
    sync_mode_visibility(app);
}

static void on_conflict_confirm(atom_widget *owner, bool accepted, void *data)
{
    (void)owner;
    resolve_conflict((giza_gui_app_t *)data, accepted);
}

static void open_conflict_confirm(giza_gui_app_t *app)
{
    char msg[360];
    if (app->win == NULL) return;
    snprintf(msg, sizeof(msg),
             "'%s' changed on disk while you were editing. "
             "Save your edits as a conflict copy and reload the disk version?",
             app->pending_id != NULL ? app->pending_id : "task");
    if (atom_confirm(app->win, "File changed on disk", msg,
                     "Save copy & reload", on_conflict_confirm, app) == 0) {
        app->modal = MODAL_CONFIRM_CONFLICT;
    }
}

static void resolve_cancel_task(giza_gui_app_t *app, bool accepted)
{
    giza_task_t *task;
    char now[21];
    char done[256];

    app->modal = MODAL_NONE;
    if (!accepted) {
        free(app->pending_id);
        app->pending_id = NULL;
        sync_mode_visibility(app);
        return;
    }
    task = app->pending_id != NULL
        ? giza_workspace_find_task(&app->ws, app->pending_id) : NULL;
    free(app->pending_id);
    app->pending_id = NULL;
    if (task == NULL || giza_now_utc(now) != GIZA_OK ||
        giza_task_set_state(task, GIZA_TASK_CANCELLED, now) != GIZA_OK) {
        set_message(app, "cancel task failed");
        update_chrome(app);
        sync_mode_visibility(app);
        return;
    }
    task->dirty = true;
    snprintf(done, sizeof(done), "%s -> cancelled", task->id);
    if (save_task(app, task) == 0)
        after_saved(app, done, giza_ui_task_project(&app->ws, task));
    sync_mode_visibility(app);
}

static void on_cancel_task_confirm(atom_widget *owner, bool accepted,
                                   void *data)
{
    (void)owner;
    resolve_cancel_task((giza_gui_app_t *)data, accepted);
}

/* ---- Actions & modals ---- */

static void switch_tab(giza_gui_app_t *app, int tab)
{
    if (tab < 0 || tab >= GIZA_TAB_COUNT) return;
    if (tab == app->tab) return;
    app->tab = tab;
    app->detail = false;
    giza_ui_detail_free(&app->detail_lines);
    app->message[0] = '\0';
    refresh(app);
}

static void back_out(giza_gui_app_t *app)
{
    if (app->detail) {
        app->detail = false;
        giza_ui_detail_free(&app->detail_lines);
        sync_mode_visibility(app);
        update_chrome(app);
    } else if (app->project_filter != NULL) {
        free(app->project_filter);
        app->project_filter = NULL;
        refresh(app);
        set_message(app, "project filter cleared");
        update_chrome(app);
    }
}

static void open_selected(giza_gui_app_t *app)
{
    if (app->detail) {
        back_out(app);
        return;
    }
    if (app->tab == GIZA_TAB_PROJECTS) {
        const giza_project_t *project = app->current < app->projects.len
            ? app->projects.items[app->current].project : NULL;
        if (project == NULL) {
            set_message(app, "no project selected");
            update_chrome(app);
            return;
        }
        free(app->project_filter);
        app->project_filter = xstrdup(project->slug != NULL
                                          ? project->slug : project->id);
        app->tab = GIZA_TAB_TODAY;
        refresh(app);
        set_message(app, "showing project %s (Esc clears)",
                    app->project_filter);
        update_chrome(app);
        return;
    }
    if (selected_task(app) == NULL) {
        set_message(app, "no task selected");
        update_chrome(app);
        return;
    }
    populate_detail(app);
    sync_mode_visibility(app);
    update_chrome(app);
}

static void do_time_start(giza_gui_app_t *app)
{
    giza_task_t *task = selected_task(app);
    const giza_time_entry_t *running;
    giza_time_entry_t *entry = NULL;
    giza_project_t *project;
    char now[21];
    char msg[256];
    giza_err_t err;

    if (task == NULL) {
        set_message(app, "no task selected");
        update_chrome(app);
        return;
    }
    running = giza_time_running_const(&app->ws);
    if (running != NULL) {
        set_message(app, "timer already running: %s (stop it first)",
                    running->id);
        update_chrome(app);
        return;
    }
    if (giza_now_utc(now) != GIZA_OK) {
        set_message(app, "cannot read current time");
        update_chrome(app);
        return;
    }
    project = giza_ui_task_project(&app->ws, task);
    err = giza_time_start(&app->ws, task->id,
                          project != NULL ? project->id : NULL, now,
                          task->billable, NULL, &entry);
    if (err != GIZA_OK || entry == NULL) {
        set_message(app, "cannot start timer: %s", giza_err_str(err));
        update_chrome(app);
        return;
    }
    snprintf(msg, sizeof(msg), "%s started %s", entry->id, entry->start);
    err = giza_save_time_entries(&app->ws);
    if (err != GIZA_OK) {
        set_message(app, "save failed: %s", giza_err_str(err));
        update_chrome(app);
        return;
    }
    after_saved(app, msg, project);
}

static void do_time_stop(giza_gui_app_t *app)
{
    const giza_time_entry_t *running = giza_time_running_const(&app->ws);
    giza_time_entry_t *entry = NULL;
    char now[21];
    char msg[256];
    char dur[32];
    giza_err_t err;

    if (running == NULL) {
        set_message(app, "no timer running");
        update_chrome(app);
        return;
    }
    if (giza_now_utc(now) != GIZA_OK) {
        set_message(app, "cannot read current time");
        update_chrome(app);
        return;
    }
    err = giza_time_stop(&app->ws, NULL, now, &entry);
    if (err != GIZA_OK || entry == NULL) {
        set_message(app, "cannot stop timer: %s", giza_err_str(err));
        update_chrome(app);
        return;
    }
    giza_time_format_duration(giza_time_entry_seconds(entry, NULL), dur,
                              sizeof(dur));
    snprintf(msg, sizeof(msg), "%s stopped %s (%s)", entry->id, entry->end,
             dur);
    err = giza_save_time_entries(&app->ws);
    if (err != GIZA_OK) {
        set_message(app, "save failed: %s", giza_err_str(err));
        update_chrome(app);
        return;
    }
    after_saved(app, msg, NULL);
}

static void do_done(giza_gui_app_t *app)
{
    giza_task_t *task = selected_task(app);
    char err[256];
    char now[21];
    char done[512];
    giza_str_list_t unblocked;
    giza_project_t *project;
    size_t pos;

    if (!giza_ui_task_editable(task, "done", err, sizeof(err))) {
        set_message(app, "%s", err);
        update_chrome(app);
        return;
    }
    {
        char tid[32];
        char successor_id[32] = "";

        snprintf(tid, sizeof(tid), "%s", task->id);
        memset(&unblocked, 0, sizeof(unblocked));
        (void)giza_find_unblocked_by(&app->ws, tid, app->today, &unblocked);
        if (giza_now_utc(now) != GIZA_OK ||
            giza_task_complete_with_recurrence(&app->ws, task, now,
                                               app->today,
                                               successor_id) != GIZA_OK) {
            giza_str_list_free(&unblocked);
            set_message(app, "cannot complete %s", tid);
            update_chrome(app);
            return;
        }
        /* Spawning a successor may have reallocated ws->tasks. */
        task = giza_workspace_find_task(&app->ws, tid);
        if (task == NULL) {
            giza_str_list_free(&unblocked);
            set_message(app, "cannot complete %s", tid);
            update_chrome(app);
            return;
        }
        free(app->pending_successor);
        app->pending_successor = successor_id[0] != '\0'
            ? xstrdup(successor_id) : NULL;
    }
    task->dirty = true;
    pos = (size_t)snprintf(done, sizeof(done), "%s -> done", task->id);
    if (app->pending_successor != NULL && pos < sizeof(done) - 1) {
        int n = snprintf(done + pos, sizeof(done) - pos, "; successor %s",
                         app->pending_successor);
        if (n > 0) pos += (size_t)n;
    }
    for (size_t i = 0; i < unblocked.len && pos < sizeof(done) - 1; i++) {
        int n = snprintf(done + pos, sizeof(done) - pos, "%s%s",
                         i == 0 ? "; unblocked: " : ", ",
                         unblocked.items[i]);
        if (n > 0) pos += (size_t)n;
    }
    giza_str_list_free(&unblocked);
    project = giza_ui_task_project(&app->ws, task);
    /* Successor first (B2): a failed successor save keeps the
     * original unsaved, reports the failure, and retains the pending
     * successor so a retry can save both. */
    {
        bool succ_saved = true;

        if (app->pending_successor != NULL) {
            giza_task_t *succ = giza_workspace_find_task(
                &app->ws, app->pending_successor);

            if (succ == NULL) {
                set_message(app, "save failed: successor not found");
                update_chrome(app);
                succ_saved = false;
            } else if (save_task(app, succ) != 0) {
                succ_saved = false;
            }
        }
        if (succ_saved && save_task(app, task) == 0)
            after_saved(app, done, project);
        if (succ_saved) {
            free(app->pending_successor);
            app->pending_successor = NULL;
        }
    }
}

static void on_modal_cancel_btn(atom_widget *btn, void *data)
{
    giza_gui_app_t *app = data;
    (void)btn;
    if (app->mw.body != NULL)
        atom_dialog_close(app->mw.body, false);
}

static void on_new_submit(atom_widget *w, void *data)
{
    giza_gui_app_t *app = data;
    const char *text = atom_entry_text_get(app->mw.entry_title);
    (void)w;
    if (text == NULL || text[0] == '\0') {
        if (app->mw.err_label != NULL)
            atom_label_text_set(app->mw.err_label, "Title cannot be blank.");
        return;
    }
    free(app->staged_text);
    app->staged_text = xstrdup(text);
    app->mw.validated = true;
    atom_dialog_close(app->mw.body, true);
}

static void on_new_finish(atom_widget *owner, bool accepted, void *data)
{
    giza_gui_app_t *app = data;
    char *title = app->staged_text;
    (void)owner;
    app->staged_text = NULL;
    app->modal = MODAL_NONE;
    memset(&app->mw, 0, sizeof(app->mw));
    if (accepted && title != NULL && title[0] != '\0')
        (void)giza_gui_app_capture(app, title);
    free(title);
    sync_mode_visibility(app);
}

static void open_new_modal(giza_gui_app_t *app)
{
    atom_widget *body, *entry, *err, *btn_row, *ok, *cancel;
    if (app->modal != MODAL_NONE) return;
    body = atom_dialog_add(app->win, 460, on_new_finish, app);
    if (body == NULL) return;
    memset(&app->mw, 0, sizeof(app->mw));
    app->mw.body = body;
    app->modal = MODAL_NEW;
    atom_box_spacing_set(body, 8);
    atom_style(atom_label_add(body, "New task"), "heading");
    entry = atom_entry_add(body);
    atom_entry_placeholder_set(entry, "Task title");
    atom_on(entry, ATOM_ACTIVATED, on_new_submit, app);
    err = atom_label_add(body, "");
    atom_style(err, "danger");
    btn_row = atom_box_add(body, ATOM_HORIZONTAL);
    atom_box_spacing_set(btn_row, 8);
    cancel = atom_button_add(btn_row, "Cancel");
    ok = atom_button_add(btn_row, "Capture");
    atom_style(ok, "accent");
    atom_on(cancel, ATOM_CLICKED, on_modal_cancel_btn, app);
    atom_on(ok, ATOM_CLICKED, on_new_submit, app);
    app->mw.entry_title = entry;
    app->mw.err_label = err;
    atom_dialog_open(body, entry);
}

static atom_widget *add_form_row(atom_widget *parent, const char *label,
                                 const char *initial, const char *placeholder)
{
    atom_widget *row = atom_box_add(parent, ATOM_HORIZONTAL);
    atom_widget *lbl;
    atom_widget *entry;
    atom_box_spacing_set(row, 8);
    lbl = atom_label_add(row, label);
    atom_min_size(lbl, 110, 0);
    atom_style(lbl, "muted");
    entry = atom_entry_add(row);
    atom_expand(entry, 1, 0);
    if (placeholder != NULL)
        atom_entry_placeholder_set(entry, placeholder);
    if (initial != NULL)
        atom_entry_text_set(entry, initial);
    return entry;
}

static void on_edit_submit(atom_widget *w, void *data)
{
    giza_gui_app_t *app = data;
    giza_task_t *task = app->pending_id != NULL
        ? giza_workspace_find_task(&app->ws, app->pending_id) : NULL;
    giza_ui_edit_fields_t f;
    char err[256] = "";
    (void)w;

    memset(&f, 0, sizeof(f));
    f.state = xstrdup(atom_entry_text_get(app->mw.e_state));
    f.project = xstrdup(atom_entry_text_get(app->mw.e_project));
    f.priority = xstrdup(atom_entry_text_get(app->mw.e_priority));
    f.scheduled = xstrdup(atom_entry_text_get(app->mw.e_scheduled));
    f.due = xstrdup(atom_entry_text_get(app->mw.e_due));
    f.wait_until = xstrdup(atom_entry_text_get(app->mw.e_wait_until));
    f.waiting_on = xstrdup(atom_entry_text_get(app->mw.e_waiting_on));
    f.resume = xstrdup(atom_entry_text_get(app->mw.e_resume));
    f.tags = xstrdup(atom_entry_text_get(app->mw.e_tags));
    f.milestone = xstrdup(atom_entry_text_get(app->mw.e_milestone));
    f.repeat = xstrdup(atom_entry_text_get(app->mw.e_repeat));

    if (task == NULL) {
        giza_ui_edit_free(&f);
        atom_label_text_set(app->mw.err_label, "Task no longer exists.");
        return;
    }
    /* Validate without mutating task until dialog closes cleanly. */
    {
        char successor_id[32] = "";

        if (!giza_ui_apply_edit_ex(&app->ws, task, &f, err, sizeof(err),
                                   successor_id)) {
            giza_ui_edit_free(&f);
            atom_label_text_set(app->mw.err_label, err);
            return;
        }
        free(app->pending_successor);
        app->pending_successor = successor_id[0] != '\0'
            ? xstrdup(successor_id) : NULL;
    }
    giza_ui_edit_free(&f);
    app->mw.validated = true;
    atom_dialog_close(app->mw.body, true);
}

static void on_edit_finish(atom_widget *owner, bool accepted, void *data)
{
    giza_gui_app_t *app = data;
    bool validated = app->mw.validated;
    giza_task_t *task = app->pending_id != NULL
        ? giza_workspace_find_task(&app->ws, app->pending_id) : NULL;
    char done[256];
    bool succ_saved = true;
    (void)owner;

    app->modal = MODAL_NONE;
    memset(&app->mw, 0, sizeof(app->mw));
    if (accepted && validated && task != NULL) {
        giza_project_t *proj = giza_ui_task_project(&app->ws, task);
        snprintf(done, sizeof(done), "%s updated", task->id);
        /* Successor first (B2), as in the done action above. */
        if (app->pending_successor != NULL) {
            giza_task_t *succ = giza_workspace_find_task(
                &app->ws, app->pending_successor);

            if (succ == NULL) {
                set_message(app, "save failed: successor not found");
                update_chrome(app);
                succ_saved = false;
            } else if (save_task(app, succ) != 0) {
                succ_saved = false;
            }
        }
        int rc = succ_saved ? save_task(app, task) : -1;
        if (rc == 0) {
            free(app->pending_id);
            app->pending_id = NULL;
            after_saved(app, done, proj);
        } else if (rc < 0) {
            free(app->pending_id);
            app->pending_id = NULL;
        }
    } else {
        free(app->pending_id);
        app->pending_id = NULL;
        app->external_conflict_note = false;
    }
    if (succ_saved) {
        free(app->pending_successor);
        app->pending_successor = NULL;
    }
    sync_mode_visibility(app);
}

static void open_edit_modal(giza_gui_app_t *app)
{
    giza_task_t *task = selected_task(app);
    giza_ui_edit_fields_t seed;
    atom_widget *body, *err, *btn_row, *ok, *cancel;
    char errbuf[256];
    char heading[256];

    if (app->modal != MODAL_NONE) return;
    if (!giza_ui_task_editable(task, "edit", errbuf, sizeof(errbuf))) {
        set_message(app, "%s", errbuf);
        update_chrome(app);
        return;
    }
    if (!giza_ui_edit_seed(&app->ws, task, &seed)) {
        set_message(app, "edit failed: out of memory");
        update_chrome(app);
        return;
    }
    body = atom_dialog_add(app->win, 540, on_edit_finish, app);
    if (body == NULL) {
        giza_ui_edit_free(&seed);
        return;
    }
    memset(&app->mw, 0, sizeof(app->mw));
    app->mw.body = body;
    app->modal = MODAL_EDIT;
    free(app->pending_id);
    app->pending_id = xstrdup(task->id);
    app->external_conflict_note = false;

    atom_box_spacing_set(body, 6);
    snprintf(heading, sizeof(heading), "Clarify / edit %s", task->id);
    atom_style(atom_label_add(body, heading), "heading");
    app->mw.e_state = add_form_row(body, "State", seed.state,
                                   "inbox/next/doing/waiting/someday/done/cancelled");
    app->mw.e_project = add_form_row(body, "Project", seed.project, "slug or blank");
    app->mw.e_priority = add_form_row(body, "Priority", seed.priority, "none/low/medium/high");
    app->mw.e_scheduled = add_form_row(body, "Scheduled", seed.scheduled, "YYYY-MM-DD");
    app->mw.e_due = add_form_row(body, "Due", seed.due, "YYYY-MM-DD");
    app->mw.e_wait_until = add_form_row(body, "Wait until", seed.wait_until, "YYYY-MM-DD");
    app->mw.e_waiting_on = add_form_row(body, "Waiting on", seed.waiting_on, "person or reason");
    app->mw.e_resume = add_form_row(body, "Resume note", seed.resume, "one-line cue");
    app->mw.e_tags = add_form_row(body, "Tags", seed.tags, "comma separated");
    app->mw.e_milestone = add_form_row(body, "Milestone", seed.milestone,
                                       "milestone ID or blank");
    app->mw.e_repeat = add_form_row(body, "Repeat", seed.repeat,
                                    "fixed 1mo / after-done 7d, or blank");
    giza_ui_edit_free(&seed);

    err = atom_label_add(body, "");
    atom_style(err, "danger");
    atom_label_wrap_set(err, true);
    app->mw.err_label = err;

    btn_row = atom_box_add(body, ATOM_HORIZONTAL);
    atom_box_spacing_set(btn_row, 8);
    cancel = atom_button_add(btn_row, "Cancel");
    ok = atom_button_add(btn_row, "Save");
    atom_style(ok, "accent");
    atom_on(cancel, ATOM_CLICKED, on_modal_cancel_btn, app);
    atom_on(ok, ATOM_CLICKED, on_edit_submit, app);
    atom_on(app->mw.e_tags, ATOM_ACTIVATED, on_edit_submit, app);
    atom_on(app->mw.e_repeat, ATOM_ACTIVATED, on_edit_submit, app);
    atom_dialog_open(body, app->mw.e_state);
}

static void on_resume_submit(atom_widget *w, void *data)
{
    giza_gui_app_t *app = data;
    (void)w;
    free(app->staged_text);
    app->staged_text = xstrdup(atom_entry_text_get(app->mw.entry_resume));
    app->mw.validated = true;
    atom_dialog_close(app->mw.body, true);
}

static void on_resume_finish(atom_widget *owner, bool accepted, void *data)
{
    giza_gui_app_t *app = data;
    char *text = app->staged_text;
    char *tid = app->pending_id;
    (void)owner;
    app->staged_text = NULL;
    app->pending_id = NULL;
    app->modal = MODAL_NONE;
    memset(&app->mw, 0, sizeof(app->mw));
    if (accepted && tid != NULL) {
        giza_task_t *task = giza_workspace_find_task(&app->ws, tid);
        char now[21];
        char done[256];
        if (task != NULL && giza_now_utc(now) == GIZA_OK &&
            giza_set_str(&task->resume_note,
                         text != NULL && text[0] != '\0' ? text : NULL) == GIZA_OK &&
            giza_set_str(&task->updated_at, now) == GIZA_OK) {
            task->dirty = true;
            snprintf(done, sizeof(done), "%s resume note saved", task->id);
            if (save_task(app, task) == 0)
                after_saved(app, done, giza_ui_task_project(&app->ws, task));
        }
    } else {
        app->external_conflict_note = false;
    }
    free(tid);
    free(text);
    sync_mode_visibility(app);
}

static void open_resume_modal(giza_gui_app_t *app)
{
    giza_task_t *task = selected_task(app);
    atom_widget *body, *entry, *btn_row, *ok, *cancel;
    char errbuf[256];
    char heading[256];

    if (app->modal != MODAL_NONE) return;
    if (!giza_ui_task_editable(task, "resume note", errbuf, sizeof(errbuf))) {
        set_message(app, "%s", errbuf);
        update_chrome(app);
        return;
    }
    body = atom_dialog_add(app->win, 500, on_resume_finish, app);
    if (body == NULL) return;
    memset(&app->mw, 0, sizeof(app->mw));
    app->mw.body = body;
    app->modal = MODAL_RESUME;
    free(app->pending_id);
    app->pending_id = xstrdup(task->id);
    app->external_conflict_note = false;

    atom_box_spacing_set(body, 8);
    snprintf(heading, sizeof(heading), "Resume note for %s", task->id);
    atom_style(atom_label_add(body, heading), "heading");
    entry = atom_entry_add(body);
    atom_entry_placeholder_set(entry, "Blank clears resume note");
    if (task->resume_note != NULL)
        atom_entry_text_set(entry, task->resume_note);
    atom_on(entry, ATOM_ACTIVATED, on_resume_submit, app);
    app->mw.err_label = atom_label_add(body, "");
    atom_style(app->mw.err_label, "danger");
    btn_row = atom_box_add(body, ATOM_HORIZONTAL);
    atom_box_spacing_set(btn_row, 8);
    cancel = atom_button_add(btn_row, "Cancel");
    ok = atom_button_add(btn_row, "Save");
    atom_style(ok, "accent");
    atom_on(cancel, ATOM_CLICKED, on_modal_cancel_btn, app);
    atom_on(ok, ATOM_CLICKED, on_resume_submit, app);
    app->mw.entry_resume = entry;
    atom_dialog_open(body, entry);
}

static void on_body_submit(atom_widget *w, void *data)
{
    giza_gui_app_t *app = data;
    const char *text = atom_entry_text_get(app->mw.text_body);
    (void)w;
    free(app->staged_text);
    app->staged_text = xstrdup(text != NULL ? text : "");
    app->mw.validated = true;
    atom_dialog_close(app->mw.body, true);
}

static void on_body_finish(atom_widget *owner, bool accepted, void *data)
{
    giza_gui_app_t *app = data;
    char *text = app->staged_text;
    char *tid = app->pending_id;
    (void)owner;
    app->staged_text = NULL;
    app->pending_id = NULL;
    app->modal = MODAL_NONE;
    memset(&app->mw, 0, sizeof(app->mw));
    if (accepted && tid != NULL && text != NULL) {
        giza_task_t *task = giza_workspace_find_task(&app->ws, tid);
        char now[21];
        char done[256];
        size_t len = strlen(text);
        if (task != NULL && giza_now_utc(now) == GIZA_OK &&
            giza_set_str_len(&task->body, &task->body_len, text, len) == GIZA_OK &&
            giza_set_str(&task->updated_at, now) == GIZA_OK) {
            task->dirty = true;
            snprintf(done, sizeof(done), "%s body saved", task->id);
            if (save_task(app, task) == 0)
                after_saved(app, done, giza_ui_task_project(&app->ws, task));
        }
    } else {
        app->external_conflict_note = false;
    }
    free(tid);
    free(text);
    sync_mode_visibility(app);
}

static void open_body_modal(giza_gui_app_t *app)
{
    giza_task_t *task = selected_task(app);
    atom_widget *body, *tv, *btn_row, *ok, *cancel;
    char errbuf[256];
    char heading[256];

    if (app->modal != MODAL_NONE) return;
    if (!giza_ui_task_editable(task, "edit body", errbuf, sizeof(errbuf))) {
        set_message(app, "%s", errbuf);
        update_chrome(app);
        return;
    }
    body = atom_dialog_add(app->win, 640, on_body_finish, app);
    if (body == NULL) return;
    memset(&app->mw, 0, sizeof(app->mw));
    app->mw.body = body;
    app->modal = MODAL_BODY;
    free(app->pending_id);
    app->pending_id = xstrdup(task->id);
    app->external_conflict_note = false;

    atom_box_spacing_set(body, 8);
    snprintf(heading, sizeof(heading), "Edit body: %s", task->id);
    atom_style(atom_label_add(body, heading), "heading");
    tv = atom_text_view_add(body);
    atom_min_size(tv, 560, 260);
    if (task->body != NULL && task->body_len > 0)
        atom_entry_text_set(tv, task->body);
    app->mw.err_label = atom_label_add(body, "");
    atom_style(app->mw.err_label, "danger");
    btn_row = atom_box_add(body, ATOM_HORIZONTAL);
    atom_box_spacing_set(btn_row, 8);
    cancel = atom_button_add(btn_row, "Cancel");
    ok = atom_button_add(btn_row, "Save");
    atom_style(ok, "accent");
    atom_on(cancel, ATOM_CLICKED, on_modal_cancel_btn, app);
    atom_on(ok, ATOM_CLICKED, on_body_submit, app);
    app->mw.text_body = tv;
    atom_dialog_open(body, tv);
}

static void on_guide_finish(atom_widget *owner, bool accepted, void *data)
{
    giza_gui_app_t *app = data;
    (void)owner;
    (void)accepted;
    app->modal = MODAL_NONE;
    memset(&app->mw, 0, sizeof(app->mw));
    sync_mode_visibility(app);
}

static void open_guide_modal(giza_gui_app_t *app)
{
    atom_widget *body, *scroller, *vbox, *close_btn;
    const tam_tui_action_t *list[COMMANDS_MAX];
    size_t n;

    if (app->modal != MODAL_NONE) return;
    body = atom_dialog_add(app->win, 500, on_guide_finish, app);
    if (body == NULL) return;
    memset(&app->mw, 0, sizeof(app->mw));
    app->mw.body = body;
    app->modal = MODAL_GUIDE;
    atom_box_spacing_set(body, 8);
    atom_style(atom_label_add(body, "Keys in tam-giza"), "heading");
    scroller = atom_scroller_add(body);
    atom_min_size(scroller, 440, 320);
    vbox = atom_box_add(scroller, ATOM_VERTICAL);
    atom_box_spacing_set(vbox, 4);
    n = tam_tui_actions_list(app->actions, "default", list, COMMANDS_MAX);
    for (size_t i = 0; i < n; i++) {
        char key[64] = "";
        char line[192];
        tam_tui_actions_key(app->actions, "default", list[i]->id,
                            key, sizeof(key));
        snprintf(line, sizeof(line), "%-14s  %s",
                 key[0] != '\0' ? key : "(unbound)",
                 list[i]->title != NULL ? list[i]->title : list[i]->id);
        atom_label_add(vbox, line);
    }
    close_btn = atom_button_add(body, "Close");
    atom_on(close_btn, ATOM_CLICKED, on_modal_cancel_btn, app);
    atom_dialog_open(body, close_btn);
}

static void on_command_chosen(atom_widget *owner, const char *id, void *data)
{
    (void)owner;
    if (id != NULL)
        giza_gui_app_action((giza_gui_app_t *)data, id);
}

static void open_commands_menu(giza_gui_app_t *app)
{
    const tam_tui_action_t *list[COMMANDS_MAX];
    struct atom_command cmds[COMMANDS_MAX];
    char keys[COMMANDS_MAX][64];
    size_t n;

    if (app->modal != MODAL_NONE) return;
    n = tam_tui_actions_list(app->actions, "default", list, COMMANDS_MAX);
    for (size_t i = 0; i < n; i++) {
        keys[i][0] = '\0';
        tam_tui_actions_key(app->actions, "default", list[i]->id,
                            keys[i], sizeof(keys[i]));
        cmds[i].id = list[i]->id;
        cmds[i].label = list[i]->title != NULL ? list[i]->title : list[i]->id;
        cmds[i].keys = keys[i][0] != '\0' ? keys[i] : NULL;
    }
    (void)atom_commands_open(app->win, cmds, n, on_command_chosen, app);
}

static void move_selection(giza_gui_app_t *app, const char *id)
{
    size_t count = row_count(app);
    int page = app->rows != NULL ? atom_rows_page_get(app->rows) : 10;
    size_t cur = app->current;

    if (count == 0) return;
    if (cur >= count) cur = count - 1;
    if (strcmp(id, "up") == 0) {
        if (cur > 0) cur--;
    } else if (strcmp(id, "down") == 0) {
        if (cur + 1 < count) cur++;
    } else if (strcmp(id, "page-up") == 0) {
        size_t step = page > 0 ? (size_t)page : 1;
        cur = cur > step ? cur - step : 0;
    } else if (strcmp(id, "page-down") == 0) {
        size_t step = page > 0 ? (size_t)page : 1;
        cur = cur + step < count ? cur + step : count - 1;
    } else if (strcmp(id, "first") == 0) {
        cur = 0;
    } else if (strcmp(id, "last") == 0) {
        cur = count - 1;
    } else {
        return;
    }
    app->current = cur;
    if (app->tab != GIZA_TAB_PROJECTS && cur < app->rows_data.len) {
        free(app->selected_id);
        app->selected_id = xstrdup(app->rows_data.items[cur].task->id);
    }
    if (app->rows != NULL)
        atom_rows_current_set(app->rows, cur, true);
}

void giza_gui_app_action(giza_gui_app_t *app, const char *id)
{
    if (app == NULL || id == NULL || app->closed) return;

    if (strcmp(id, "guidance") == 0) {
        open_guide_modal(app);
        return;
    }
    if (strcmp(id, "execute") == 0) {
        open_commands_menu(app);
        return;
    }
    if (strcmp(id, "quit") == 0) {
        app->quit = true;
        if (app->in_display_loop)
            atom_quit(0);
        return;
    }
    if (app->modal != MODAL_NONE || app->conflict_pending) return;

    if (app->detail) {
        if (strcmp(id, "up") == 0 || strcmp(id, "down") == 0 ||
            strcmp(id, "page-up") == 0 || strcmp(id, "page-down") == 0 ||
            strcmp(id, "first") == 0 || strcmp(id, "last") == 0) {
            return; /* Let atom_scroller handle scrolling keys natively. */
        }
    } else if (strcmp(id, "up") == 0 || strcmp(id, "down") == 0 ||
               strcmp(id, "page-up") == 0 || strcmp(id, "page-down") == 0 ||
               strcmp(id, "first") == 0 || strcmp(id, "last") == 0) {
        move_selection(app, id);
        return;
    }

    if (strcmp(id, "cancel") == 0) {
        back_out(app);
    } else if (strcmp(id, "pause") == 0) {
        set_message(app, "pause is only for text terminals");
        update_chrome(app);
    } else if (strcmp(id, "open") == 0) {
        open_selected(app);
    } else if (strcmp(id, "next-pane") == 0 ||
               strcmp(id, "previous-pane") == 0) {
        if (app->detail) back_out(app);
        else open_selected(app);
    } else if (strcmp(id, "next-tab") == 0) {
        switch_tab(app, (app->tab + 1) % GIZA_TAB_COUNT);
    } else if (strcmp(id, "previous-tab") == 0) {
        switch_tab(app, (app->tab + GIZA_TAB_COUNT - 1) % GIZA_TAB_COUNT);
    } else if (strncmp(id, "tab-", 4) == 0) {
        int n = atoi(id + 4);
        if (n >= 1 && n <= GIZA_TAB_COUNT) switch_tab(app, n - 1);
    } else if (strcmp(id, "find") == 0) {
        if (!app->detail && app->find_bar != NULL)
            atom_find_bar_open(app->find_bar, "Search",
                               app->search_text != NULL ? app->search_text : "",
                               false);
    } else if (strcmp(id, "new") == 0) {
        open_new_modal(app);
    } else if (strcmp(id, "edit") == 0) {
        open_edit_modal(app);
    } else if (strcmp(id, "done") == 0) {
        do_done(app);
    } else if (strcmp(id, "time-start") == 0) {
        do_time_start(app);
    } else if (strcmp(id, "time-stop") == 0) {
        do_time_stop(app);
    } else if (strcmp(id, "cancel-task") == 0) {
        giza_task_t *task = selected_task(app);
        char errbuf[256];
        char question[300];
        if (!giza_ui_task_editable(task, "cancel task",
                                   errbuf, sizeof(errbuf))) {
            set_message(app, "%s", errbuf);
            update_chrome(app);
            return;
        }
        free(app->pending_id);
        app->pending_id = xstrdup(task->id);
        snprintf(question, sizeof(question), "Cancel task '%s'?",
                 task->title != NULL ? task->title : task->id);
        if (atom_confirm(app->win, "Cancel task", question, "Cancel task",
                         on_cancel_task_confirm, app) == 0)
            app->modal = MODAL_CONFIRM_CANCEL;
    } else if (strcmp(id, "resume-note") == 0) {
        if (app->detail) {
            app->detail = false;
            giza_ui_detail_free(&app->detail_lines);
            sync_mode_visibility(app);
        }
        open_resume_modal(app);
    } else if (strcmp(id, "edit-body") == 0) {
        open_body_modal(app);
    } else if (strcmp(id, "reload") == 0) {
        (void)reload_workspace_quiet(app, false, "workspace reloaded");
    }
}

bool giza_gui_app_key(giza_gui_app_t *app, const tam_key_event_t *key)
{
    const char *id;
    if (app == NULL || key == NULL || app->closed) return false;
    if (app->modal != MODAL_NONE) return false;
    id = tam_tui_actions_press(app->actions, "default", &app->press, key);
    if (id != NULL) {
        giza_gui_app_action(app, id);
        return true;
    }
    return tam_tui_press_waiting(&app->press);
}

/* ---- Callbacks for widgets ---- */

static size_t rows_count_cb(void *data)
{
    return row_count((giza_gui_app_t *)data);
}

static enum atom_rows_ink ink_of(giza_ui_role_t role)
{
    switch (role) {
    case GIZA_UI_ROLE_WARNING: return ATOM_ROWS_ALERT;
    case GIZA_UI_ROLE_ACCENT:  return ATOM_ROWS_ACCENT;
    case GIZA_UI_ROLE_DIM:     return ATOM_ROWS_MUTED;
    default:                   return ATOM_ROWS_NORMAL;
    }
}

static void rows_fill_cb(void *data, size_t index, struct atom_rows_row *out)
{
    giza_gui_app_t *app = data;
    giza_ui_role_t role = GIZA_UI_ROLE_NORMAL;

    if (app->tab == GIZA_TAB_PROJECTS) {
        giza_ui_project_cells(&app->projects.items[index],
                              app->cellbuf, &role);
        for (int i = 0; i < 6; i++) out->cells[i] = app->cellbuf[i];
        out->ink = ink_of(role);
        return;
    }
    giza_ui_task_cells(&app->rows_data.items[index], app->cellbuf, &role);
    for (int i = 0; i < 5; i++) out->cells[i] = app->cellbuf[i];
    out->ink = ink_of(role);
    if (app->rows_data.items[index].task->state == GIZA_TASK_DOING &&
        out->ink == ATOM_ROWS_NORMAL)
        out->ink = ATOM_ROWS_STRONG;
}

static void rows_press_cb(void *data, size_t index, bool again)
{
    giza_gui_app_t *app = data;
    if (index == ATOM_ROWS_NONE || index >= row_count(app)) return;
    app->current = index;
    if (app->tab != GIZA_TAB_PROJECTS && index < app->rows_data.len) {
        free(app->selected_id);
        app->selected_id = xstrdup(app->rows_data.items[index].task->id);
    }
    atom_rows_current_set(app->rows, index, false);
    if (again) open_selected(app);
}

static bool rows_key_cb(void *data, const tam_key_event_t *key)
{
    return giza_gui_app_key((giza_gui_app_t *)data, key);
}

static void on_tab_click(atom_widget *btn, void *data)
{
    giza_gui_app_t *app = data;
    for (int i = 0; i < GIZA_TAB_COUNT; i++) {
        if (app->tab_btns[i] == btn) {
            switch_tab(app, i);
            break;
        }
    }
}

/* Shared by the find-bar callback and giza_gui_app_search(). */
static void apply_search(giza_gui_app_t *app, const char *text)
{
    free(app->search_text);
    app->search_text = text[0] != '\0' ? xstrdup(text) : NULL;
    app->tab = GIZA_TAB_SEARCH;
    app->detail = false;
    giza_ui_detail_free(&app->detail_lines);
    refresh(app);
    sync_mode_visibility(app);
}

static void on_find_done(atom_widget *bar, const char *text, void *data)
{
    giza_gui_app_t *app = data;
    (void)bar;
    if (text == NULL) {
        sync_mode_visibility(app);
        return;
    }
    apply_search(app, text);
    atom_find_bar_close(app->find_bar);
    sync_mode_visibility(app);
}

static bool evdev_to_key(uint32_t code, unsigned amods, const char *keysym,
                         tam_key_event_t *out)
{
    memset(out, 0, sizeof(*out));
    if (amods & ATOM_MOD_SHIFT) out->mods |= TAM_MOD_SHIFT;
    if (amods & ATOM_MOD_ALT)   out->mods |= TAM_MOD_ALT;
    if (amods & ATOM_MOD_CTRL)  out->mods |= TAM_MOD_CTRL;

    switch (code) {
    case ATOM_KEY_ESC:       out->type = TAM_KEY_ESC;       return true;
    case ATOM_KEY_ENTER:
    case ATOM_KEY_KPENTER:   out->type = TAM_KEY_ENTER;     return true;
    case ATOM_KEY_TAB:       out->type = TAM_KEY_TAB;       return true;
    case ATOM_KEY_BACKSPACE: out->type = TAM_KEY_BACKSPACE; return true;
    case ATOM_KEY_UP:        out->type = TAM_KEY_UP;        return true;
    case ATOM_KEY_DOWN:      out->type = TAM_KEY_DOWN;      return true;
    case ATOM_KEY_LEFT:      out->type = TAM_KEY_LEFT;      return true;
    case ATOM_KEY_RIGHT:     out->type = TAM_KEY_RIGHT;     return true;
    case ATOM_KEY_HOME:      out->type = TAM_KEY_HOME;      return true;
    case ATOM_KEY_END:       out->type = TAM_KEY_END;       return true;
    case ATOM_KEY_PAGEUP:    out->type = TAM_KEY_PAGE_UP;   return true;
    case ATOM_KEY_PAGEDOWN:  out->type = TAM_KEY_PAGE_DOWN; return true;
    case ATOM_KEY_DELETE:    out->type = TAM_KEY_DELETE;    return true;
    case ATOM_KEY_SPACE:
        out->type = TAM_KEY_CHAR;
        out->codepoint = ' ';
        return true;
    default: break;
    }
    if (keysym != NULL && keysym[0] != '\0' && keysym[1] == '\0') {
        out->type = TAM_KEY_CHAR;
        out->codepoint = (unsigned char)keysym[0];
        return true;
    }
    return false;
}

static bool on_win_key_filter(atom_widget *win, uint32_t code, unsigned mods,
                              const char *keysym, bool pressed, void *data)
{
    giza_gui_app_t *app = data;
    tam_key_event_t ev;
    (void)win;

    if (!pressed || app->closed) return false;
    if (app->modal != MODAL_NONE || atom_find_bar_is_open(app->find_bar))
        return false;
    /* Let atom_rows's own .key callback handle keys when it is focused. */
    if (!app->detail && app->rows != NULL && atom_focused(app->rows))
        return false;
    if (!evdev_to_key(code, mods, keysym, &ev)) return false;
    return giza_gui_app_key(app, &ev);
}

static void on_win_close(atom_widget *win, void *data)
{
    giza_gui_app_t *app = data;
    (void)win;
    app->quit = true;
    if (app->in_display_loop)
        atom_quit(0);
}

/* ---- External change watching & keys reload ---- */

static void on_keys_file(int fd, unsigned events, void *data)
{
    giza_gui_app_t *app = data;
    (void)events;
    if (tam_tui_keys_signaled(app->actions, fd)) {
        char err[256] = "";
        if (tam_tui_actions_reload(app->actions, err, sizeof(err)) == 0)
            set_message(app, "Keys reloaded");
        else
            set_message(app, "%s", err[0] != '\0' ? err : "Could not reload keys");
        make_hints(app);
        update_chrome(app);
    }
}

int giza_gui_app_check_external(giza_gui_app_t *app)
{
    ws_snapshot_t fresh;
    bool pending_changed = false;

    if (app == NULL || app->closed) return 0;
    memset(&fresh, 0, sizeof(fresh));
    snap_take(app->ws_path, &fresh);
    if (snap_equals(&app->snap, &fresh)) {
        snap_free(&fresh);
        return 0;
    }
    if (editing_modal_open(app) && app->pending_id != NULL) {
        char rel[160];
        snprintf(rel, sizeof(rel), "tasks/%s.md", app->pending_id);
        pending_changed = snap_file_changed(&app->snap, &fresh, rel);
    }
    if (editing_modal_open(app)) {
        snap_free(&fresh);
        if (pending_changed) {
            app->external_conflict_note = true;
            set_message(app, "External change detected in %s; "
                             "saving will prompt", app->pending_id);
            if (app->mw.err_label != NULL)
                atom_label_text_set(app->mw.err_label,
                                    "Task changed on disk while open; "
                                    "Save will prompt for conflict copy.");
            update_chrome(app);
            return 2;
        }
        return 0;
    }
    snap_free(&fresh);
    if (reload_workspace_quiet(app, true, "Reloaded external changes"))
        return 1;
    return -1;
}

static bool on_debounce_timer(void *data)
{
    giza_gui_app_t *app = data;
    app->debounce_timer = 0;
    (void)giza_gui_app_check_external(app);
    return false;
}

static bool on_fallback_timer(void *data)
{
    giza_gui_app_t *app = data;
    (void)giza_gui_app_check_external(app);
    if (app->watch_enabled && app->watch_fallback && !app->closed)
        return true;
    app->fallback_timer = 0;
    return false;
}

static void on_dir_event(int id, unsigned events, void *data)
{
    giza_gui_app_t *app = data;
    (void)id;
    (void)events;
    if (app->closed || app->debounce_timer != 0) return;
    app->debounce_timer = atom_loop_timer(atom_main_loop(),
                                          WATCH_DEBOUNCE_MS,
                                          on_debounce_timer, app);
}

static void add_watch_dir(giza_gui_app_t *app, const char *path)
{
    int wid;
    int *next;
    if (app->watch == NULL || path == NULL) return;
    wid = tam_watch_add_dir(app->watch, path, on_dir_event, app);
    if (wid <= 0) {
        app->watch_fallback = true;
        return;
    }
    next = realloc(app->watch_ids, (app->watch_ids_len + 1) * sizeof(*next));
    if (next == NULL) return;
    app->watch_ids = next;
    app->watch_ids[app->watch_ids_len++] = wid;
}

static void clear_watches(giza_gui_app_t *app)
{
    if (app->watch != NULL) {
        for (size_t i = 0; i < app->watch_ids_len; i++)
            tam_watch_remove(app->watch, app->watch_ids[i]);
    }
    free(app->watch_ids);
    app->watch_ids = NULL;
    app->watch_ids_len = 0;
}

static void rebuild_watches(giza_gui_app_t *app)
{
    char *dir;
    DIR *dp;
    struct dirent *de;

    if (!app->watch_enabled) return;
    clear_watches(app);
    app->watch_fallback = false;
    if (app->watch == NULL)
        app->watch = tam_watch_new(atom_main_loop(), 0);
    if (app->watch == NULL) {
        app->watch_fallback = true;
    } else {
        add_watch_dir(app, app->ws_path);
        dir = tam_path_join(app->ws_path, "projects");
        if (dir != NULL) {
            struct stat st;
            if (stat(dir, &st) == 0 && S_ISDIR(st.st_mode))
                add_watch_dir(app, dir);
            free(dir);
        }
        dir = tam_path_join(app->ws_path, "tasks");
        if (dir != NULL) {
            struct stat st;
            if (stat(dir, &st) == 0 && S_ISDIR(st.st_mode))
                add_watch_dir(app, dir);
            free(dir);
        }
        dir = tam_path_join(app->ws_path, "archive");
        if (dir != NULL) {
            dp = opendir(dir);
            if (dp != NULL) {
                while ((de = readdir(dp)) != NULL) {
                    char *sub;
                    struct stat st;
                    if (strcmp(de->d_name, ".") == 0 ||
                        strcmp(de->d_name, "..") == 0)
                        continue;
                    sub = tam_path_join(dir, de->d_name);
                    if (sub != NULL && stat(sub, &st) == 0 && S_ISDIR(st.st_mode))
                        add_watch_dir(app, sub);
                    free(sub);
                }
                closedir(dp);
            }
            free(dir);
        }
    }
    if (app->watch_fallback && app->fallback_timer == 0) {
        app->fallback_timer = atom_loop_timer(atom_main_loop(),
                                              WATCH_FALLBACK_MS,
                                              on_fallback_timer, app);
    } else if (!app->watch_fallback && app->fallback_timer != 0) {
        atom_loop_timer_cancel(atom_main_loop(), app->fallback_timer);
        app->fallback_timer = 0;
    }
}

/* ---- Open / close ---- */

static void compute_ws_name(const char *path, char out[128])
{
    size_t len = strlen(path);
    const char *base;
    while (len > 1 && path[len - 1] == '/') len--;
    base = path + len;
    while (base > path && base[-1] != '/') base--;
    if (base < path + len)
        snprintf(out, 128, "%.*s", (int)(path + len - base), base);
    else
        snprintf(out, 128, "%s", path);
}

giza_gui_app_t *giza_gui_app_open(atom_widget *win,
                                  const char *workspace,
                                  const char *today,
                                  bool enable_watch,
                                  char *errbuf, size_t errcap)
{
    giza_gui_app_t *app;
    struct stat st;
    char *conf;
    giza_parse_err_t perr;
    giza_err_t err;
    char keyerr[256] = "";
    atom_widget *root, *tab_bar, *content;
    struct atom_rows_model rmodel;
    struct atom_find_bar_model fmodel;

    if (win == NULL || workspace == NULL) {
        if (errbuf != NULL && errcap > 0)
            snprintf(errbuf, errcap, "invalid window or workspace");
        return NULL;
    }
    app = calloc(1, sizeof(*app));
    if (app == NULL) {
        if (errbuf != NULL && errcap > 0)
            snprintf(errbuf, errcap, "out of memory");
        return NULL;
    }
    app->keys_fd = -1;
    app->win = win;
    app->watch_enabled = enable_watch;
    app->ws_path = xstrdup(workspace);
    compute_ws_name(workspace, app->ws_name);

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
    make_hints(app);

    /* Build widget tree matching tam-view / tam-edit chrome. */
    atom_style(win, "flush");
    root = atom_box_add(win, ATOM_VERTICAL);
    atom_expand(root, 1, 1);
    atom_box_padding_set(root, 0);
    atom_box_spacing_set(root, 0);

    app->header = atom_win_header_add(root, "tam-giza", TAM_GIZA_VERSION);
    tab_bar = atom_box_add(root, ATOM_HORIZONTAL);
    atom_box_padding_set(tab_bar, 6);
    atom_box_spacing_set(tab_bar, 4);
    for (int i = 0; i < GIZA_TAB_COUNT; i++) {
        app->tab_btns[i] = atom_button_add(tab_bar, GIZA_TAB_NAMES[i]);
        if (app->tab_btns[i] != NULL)
            atom_on(app->tab_btns[i], ATOM_CLICKED, on_tab_click, app);
    }
    atom_separator_add(root);

    content = atom_box_add(root, ATOM_VERTICAL);
    atom_expand(content, 1, 1);
    atom_box_padding_set(content, 0);
    atom_box_spacing_set(content, 0);

    memset(&rmodel, 0, sizeof(rmodel));
    rmodel.count = rows_count_cb;
    rmodel.row = rows_fill_cb;
    rmodel.press = rows_press_cb;
    rmodel.key = rows_key_cb;
    rmodel.data = app;
    app->rows = atom_rows_add(content, &rmodel);
    atom_expand(app->rows, 1, 1);

    app->detail_scroller = atom_scroller_add(content);
    atom_expand(app->detail_scroller, 1, 1);
    atom_scroller_keyboard_set(app->detail_scroller, true);
    atom_visible_set(app->detail_scroller, false);
    clear_detail_widgets(app);

    memset(&fmodel, 0, sizeof(fmodel));
    fmodel.done = on_find_done;
    fmodel.data = app;
    app->find_bar = atom_find_bar_add(root, &fmodel);
    app->status = atom_status_add(root);

    atom_win_key_filter_set(win, on_win_key_filter, app);
    (void)atom_on(win, ATOM_CLOSE, on_win_close, app);

    app->tab = GIZA_TAB_TODAY;
    record_saved_snapshot(app);
    refresh(app);

    if (enable_watch) {
        rebuild_watches(app);
        app->keys_fd = tam_tui_keys_watch(app->actions);
        if (app->keys_fd >= 0)
            atom_loop_watch(atom_main_loop(), app->keys_fd, ATOM_FD_READ,
                            on_keys_file, app);
    }
    return app;
}

void giza_gui_app_free(giza_gui_app_t *app)
{
    struct atom_loop *loop;
    if (app == NULL) return;
    app->closed = true;
    loop = atom_main_loop();
    if (app->debounce_timer != 0) {
        atom_loop_timer_cancel(loop, app->debounce_timer);
        app->debounce_timer = 0;
    }
    if (app->fallback_timer != 0) {
        atom_loop_timer_cancel(loop, app->fallback_timer);
        app->fallback_timer = 0;
    }
    if (app->keys_fd >= 0) {
        atom_loop_unwatch(loop, app->keys_fd);
        close(app->keys_fd);
        app->keys_fd = -1;
    }
    clear_watches(app);
    tam_watch_free(app->watch);
    app->watch = NULL;
    snap_free(&app->snap);
    giza_query_result_free(&app->rows_data);
    giza_project_list_free(&app->projects);
    giza_ui_detail_free(&app->detail_lines);
    giza_ui_edit_free(&app->staged_edit);
    free(app->pending_successor);
    free(app->staged_text);
    free(app->pending_id);
    free(app->selected_id);
    free(app->project_filter);
    free(app->search_text);
    tam_tui_actions_free(app->actions);
    giza_workspace_free(&app->ws);
    free(app->ws_path);
    free(app);
}

/* ---- State accessors & test helpers ---- */

bool giza_gui_app_quit(const giza_gui_app_t *app)
{
    return app != NULL && app->quit;
}

int giza_gui_app_tab(const giza_gui_app_t *app)
{
    return app != NULL ? app->tab : -1;
}

bool giza_gui_app_in_detail(const giza_gui_app_t *app)
{
    return app != NULL && app->detail;
}

size_t giza_gui_app_row_count(const giza_gui_app_t *app)
{
    return app != NULL ? row_count(app) : 0;
}

const char *giza_gui_app_selected_id(const giza_gui_app_t *app)
{
    return app != NULL ? app->selected_id : NULL;
}

const char *giza_gui_app_status(const giza_gui_app_t *app)
{
    return app != NULL ? app->message : "";
}

bool giza_gui_app_conflict_pending(const giza_gui_app_t *app)
{
    return app != NULL && app->conflict_pending;
}

bool giza_gui_app_modal_open(const giza_gui_app_t *app)
{
    return app != NULL && app->modal != MODAL_NONE;
}

const char *giza_gui_app_search_text(const giza_gui_app_t *app)
{
    return app != NULL ? app->search_text : NULL;
}

int giza_gui_app_capture(giza_gui_app_t *app, const char *title)
{
    giza_task_t task;
    giza_task_t *added = NULL;
    char idbuf[32];
    char now[21];
    char done[256];
    giza_err_t err;

    if (app == NULL || title == NULL || title[0] == '\0') {
        if (app != NULL) {
            set_message(app, "new task cancelled (blank title)");
            update_chrome(app);
        }
        return -1;
    }
    if (giza_workspace_next_task_id(&app->ws, app->today, idbuf) != GIZA_OK ||
        giza_now_utc(now) != GIZA_OK) {
        set_message(app, "cannot create task");
        update_chrome(app);
        return -1;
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
        giza_task_free(&task);
        set_message(app, "cannot create task: %s", giza_err_str(err));
        update_chrome(app);
        return -1;
    }
    free(app->selected_id);
    app->selected_id = xstrdup(idbuf);
    snprintf(done, sizeof(done), "captured %s", idbuf);
    if (save_task(app, added) == 0) {
        after_saved(app, done, NULL);
        return 0;
    }
    refresh(app);
    return -1;
}

int giza_gui_app_edit_fields(giza_gui_app_t *app,
                             const char *state, const char *project,
                             const char *priority, const char *scheduled,
                             const char *due, const char *wait_until,
                             const char *waiting_on, const char *resume,
                             const char *tags)
{
    giza_task_t *task;
    giza_ui_edit_fields_t f;
    char err[256] = "";
    char done[256];
    int rc;

    if (app == NULL) return -1;
    task = selected_task(app);
    memset(&f, 0, sizeof(f));
    f.state = xstrdup(state);
    f.project = xstrdup(project);
    f.priority = xstrdup(priority);
    f.scheduled = xstrdup(scheduled);
    f.due = xstrdup(due);
    f.wait_until = xstrdup(wait_until);
    f.waiting_on = xstrdup(waiting_on);
    f.resume = xstrdup(resume);
    f.tags = xstrdup(tags);
    /* This driver has no milestone/repeat fields: keep the task's. */
    f.milestone = xstrdup(task != NULL ? task->milestone_id : NULL);
    f.repeat = xstrdup("");
    if (task != NULL && task->repeat.mode != GIZA_REPEAT_NONE) {
        char rule[32];

        if (giza_repeat_to_str(&task->repeat, rule, sizeof(rule)) >= 0) {
            free(f.repeat);
            f.repeat = xstrdup(rule);
        }
    }
    {
        char successor_id[32] = "";

        if (!giza_ui_apply_edit_ex(&app->ws, task, &f, err, sizeof(err),
                                   successor_id)) {
            giza_ui_edit_free(&f);
            set_message(app, "%s", err);
            update_chrome(app);
            return -1;
        }
        giza_ui_edit_free(&f);
        /* Spawning a successor may have reallocated ws->tasks. */
        task = selected_task(app);
        if (task == NULL) return -1;
        snprintf(done, sizeof(done), "%s updated", task->id);
        rc = save_task(app, task);
        if (rc == 0 && successor_id[0] != '\0') {
            giza_task_t *succ =
                giza_workspace_find_task(&app->ws, successor_id);
            if (succ != NULL)
                rc = save_task(app, succ);
        }
    }
    if (rc == 0)
        after_saved(app, done, giza_ui_task_project(&app->ws, task));
    return rc;
}

int giza_gui_app_set_resume(giza_gui_app_t *app, const char *resume)
{
    giza_task_t *task;
    char errbuf[256];
    char now[21];
    char done[256];
    int rc;

    if (app == NULL) return -1;
    task = selected_task(app);
    if (!giza_ui_task_editable(task, "resume note", errbuf, sizeof(errbuf))) {
        set_message(app, "%s", errbuf);
        update_chrome(app);
        return -1;
    }
    if (giza_now_utc(now) != GIZA_OK ||
        giza_set_str(&task->resume_note,
                     resume != NULL && resume[0] != '\0' ? resume : NULL) != GIZA_OK ||
        giza_set_str(&task->updated_at, now) != GIZA_OK) {
        set_message(app, "resume note failed");
        update_chrome(app);
        return -1;
    }
    task->dirty = true;
    snprintf(done, sizeof(done), "%s resume note saved", task->id);
    rc = save_task(app, task);
    if (rc == 0)
        after_saved(app, done, giza_ui_task_project(&app->ws, task));
    return rc;
}

int giza_gui_app_set_body(giza_gui_app_t *app, const char *body)
{
    giza_task_t *task;
    char errbuf[256];
    char now[21];
    char done[256];
    int rc;
    size_t len;

    if (app == NULL) return -1;
    task = selected_task(app);
    if (!giza_ui_task_editable(task, "edit body", errbuf, sizeof(errbuf))) {
        set_message(app, "%s", errbuf);
        update_chrome(app);
        return -1;
    }
    len = body != NULL ? strlen(body) : 0;
    if (giza_now_utc(now) != GIZA_OK ||
        giza_set_str_len(&task->body, &task->body_len,
                         body != NULL ? body : "", len) != GIZA_OK ||
        giza_set_str(&task->updated_at, now) != GIZA_OK) {
        set_message(app, "edit body failed");
        update_chrome(app);
        return -1;
    }
    task->dirty = true;
    snprintf(done, sizeof(done), "%s body saved", task->id);
    rc = save_task(app, task);
    if (rc == 0)
        after_saved(app, done, giza_ui_task_project(&app->ws, task));
    return rc;
}

void giza_gui_app_answer_conflict(giza_gui_app_t *app, bool save_copy)
{
    if (app == NULL || !app->conflict_pending) return;
    resolve_conflict(app, save_copy);
}

void giza_gui_app_answer_cancel(giza_gui_app_t *app, bool accepted)
{
    if (app == NULL || app->modal != MODAL_CONFIRM_CANCEL) return;
    resolve_cancel_task(app, accepted);
}

void giza_gui_app_search(giza_gui_app_t *app, const char *text)
{
    if (app == NULL) return;
    if (text == NULL) {
        sync_mode_visibility(app);
        return;
    }
    apply_search(app, text);
}

void giza_gui_app_cancel_modal(giza_gui_app_t *app)
{
    if (app == NULL || app->mw.body == NULL) return;
    atom_dialog_close(app->mw.body, false);
}

/* ---- Interactive Wayland entry point ---- */

int giza_gui_main(const char *workspace, const char *today)
{
    atom_widget *win;
    giza_gui_app_t *app;
    char err[512] = "";
    int rc;

    if (atom_init() < 0) {
        fprintf(stderr, "tam-giza: %s\n", atom_error());
        return 1;
    }
    win = atom_win_add("tam-giza", GUI_APP_ID, GUI_WIDTH, GUI_HEIGHT);
    if (win == NULL) {
        fprintf(stderr, "tam-giza: %s\n", atom_error());
        atom_shutdown();
        return 1;
    }
    app = giza_gui_app_open(win, workspace, today, true, err, sizeof(err));
    if (app == NULL) {
        fprintf(stderr, "tam-giza: %s\n",
                err[0] != '\0' ? err : "cannot open window");
        atom_del(win);
        atom_shutdown();
        return 1;
    }
    app->in_display_loop = true;
    rc = atom_run();
    app->in_display_loop = false;
    giza_gui_app_free(app);
    atom_shutdown();
    return rc == 0 ? 0 : 1;
}
