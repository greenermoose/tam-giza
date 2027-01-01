#include "giza_presenter.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const GIZA_TAB_NAMES[GIZA_TAB_COUNT] = {
    "Inbox", "Today", "Next", "Waiting", "Projects", "Stale", "Search"
};

/* Shared app keys use the standard action ids (guidance, execute, quit,
 * cancel, pause) so user key files and --binds agree with the standard
 * Ctrl map; list keys come from tam_tui_actions_add_list. */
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
    {"time-start", "Start timer on task", {"t"}, TAM_TUI_HINT | TAM_TUI_MENU},
    {"time-stop", "Stop timer", {"T"}, TAM_TUI_MENU},
};

static char *xstrdup(const char *s)
{
    return s != NULL ? strdup(s) : NULL;
}

static bool str_eq(const char *a, const char *b)
{
    a = a != NULL ? a : "";
    b = b != NULL ? b : "";
    return strcmp(a, b) == 0;
}

static char *xstrndup(const char *s, size_t n)
{
    char *copy = malloc(n + 1);
    if (copy == NULL) return NULL;
    memcpy(copy, s, n);
    copy[n] = '\0';
    return copy;
}

static int write_binds(void *ctx, const char *bytes, size_t len)
{
    return fwrite(bytes, 1, len, (FILE *)ctx) == len ? 0 : -1;
}

giza_view_t giza_ui_view_for_tab(int tab)
{
    static const giza_view_t map[GIZA_TAB_COUNT] = {
        GIZA_VIEW_INBOX, GIZA_VIEW_TODAY, GIZA_VIEW_NEXT,
        GIZA_VIEW_WAITING, GIZA_VIEW_INBOX, GIZA_VIEW_STALE,
        GIZA_VIEW_SEARCH
    };
    if (tab < 0 || tab >= GIZA_TAB_COUNT) return GIZA_VIEW_TODAY;
    return map[tab];
}

tam_tui_actions_t *giza_ui_build_actions(char *errbuf, size_t errcap)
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

int giza_ui_print_binds(FILE *out)
{
    char err[256] = "";
    tam_tui_actions_t *actions = giza_ui_build_actions(err, sizeof(err));
    if (err[0] != '\0')
        fprintf(stderr, "tam-giza: %s\n", err);
    if (actions == NULL) return 1;
    int rc = tam_tui_actions_binds(actions, write_binds, out);
    tam_tui_actions_free(actions);
    return rc == 0 ? 0 : 1;
}

static bool detail_push(giza_ui_detail_lines_t *out, const char *text,
                        giza_ui_role_t role)
{
    size_t n = out->len;
    char **lines = realloc(out->lines, (n + 1) * sizeof(*lines));
    giza_ui_role_t *roles = realloc(out->roles, (n + 1) * sizeof(*roles));
    if (lines == NULL || roles == NULL) {
        if (lines != NULL) out->lines = lines;
        if (roles != NULL) out->roles = roles;
        return false;
    }
    out->lines = lines;
    out->roles = roles;
    out->lines[n] = xstrdup(text != NULL ? text : "");
    if (out->lines[n] == NULL) return false;
    out->roles[n] = role;
    out->len = n + 1;
    return true;
}

static bool detail_pushf(giza_ui_detail_lines_t *out, giza_ui_role_t role,
                         const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return detail_push(out, buf, role);
}

void giza_ui_detail_free(giza_ui_detail_lines_t *out)
{
    if (out == NULL) return;
    for (size_t i = 0; i < out->len; i++) free(out->lines[i]);
    free(out->lines);
    free(out->roles);
    memset(out, 0, sizeof(*out));
}

char *giza_ui_join_tags(const giza_task_t *task)
{
    size_t total = 1;
    char *joined;
    size_t pos = 0;

    if (task == NULL) return xstrdup("");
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

void giza_ui_detail_build(const giza_workspace_t *ws,
                          const giza_task_row_t *row,
                          const char *today,
                          giza_ui_detail_lines_t *out)
{
    const giza_task_t *task;
    const giza_project_t *project;
    giza_wait_info_t wait;
    char meta[1200];
    size_t pos;

    giza_ui_detail_free(out);
    if (ws == NULL || row == NULL || row->task == NULL) return;
    task = row->task;
    project = row->project;

    detail_push(out, task->title, GIZA_UI_ROLE_TITLE);
    detail_pushf(out, GIZA_UI_ROLE_DIM, "%s  state: %s  priority: %s",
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
    detail_push(out, meta, GIZA_UI_ROLE_NORMAL);

    if (task->tags.len > 0) {
        char *joined = giza_ui_join_tags(task);
        detail_pushf(out, GIZA_UI_ROLE_NORMAL, "Tags: %s",
                     joined != NULL ? joined : "");
        free(joined);
    }
    if (task->waiting_on != NULL)
        detail_pushf(out, GIZA_UI_ROLE_WARNING, "Waiting on: %s",
                     task->waiting_on);
    if (task->milestone_id != NULL) {
        const giza_milestone_t *ms =
            giza_workspace_find_milestone_const(ws, task->milestone_id);
        if (ms != NULL)
            detail_pushf(out, GIZA_UI_ROLE_NORMAL, "Milestone: %s (%s)",
                         ms->name != NULL ? ms->name : task->milestone_id,
                         task->milestone_id);
        else
            detail_pushf(out, GIZA_UI_ROLE_WARNING, "Milestone: %s (missing)",
                         task->milestone_id);
    }
    if (task->repeat.mode != GIZA_REPEAT_NONE) {
        char rule[32];

        if (giza_repeat_to_str(&task->repeat, rule, sizeof(rule)) >= 0)
            detail_pushf(out, GIZA_UI_ROLE_NORMAL, "Repeat: %s", rule);
    }

    memset(&wait, 0, sizeof(wait));
    if (today != NULL &&
        giza_task_eval_wait(ws, task, today, &wait) == GIZA_OK &&
        wait.reasons != GIZA_WAIT_NONE) {
        char reasons[96];
        const char *text = giza_wait_reasons_to_str(wait.reasons);
        snprintf(reasons, sizeof(reasons), "%s", text);
        detail_pushf(out, GIZA_UI_ROLE_WARNING, "Waiting reasons: %s",
                     reasons);
    }
    giza_wait_info_free(&wait);

    for (size_t i = 0; i < task->blocked_by.len; i++) {
        const char *bid = task->blocked_by.items[i];
        const giza_task_t *blocker = giza_workspace_find_task_const(ws, bid);
        if (blocker != NULL)
            detail_pushf(out, GIZA_UI_ROLE_NORMAL, "Blocked by: %s %s", bid,
                         blocker->title != NULL ? blocker->title : "");
        else
            detail_pushf(out, GIZA_UI_ROLE_WARNING,
                         "Blocked by: %s (missing)", bid);
    }

    if (row->overdue)
        detail_pushf(out, GIZA_UI_ROLE_WARNING, "Overdue (due %s)",
                     task->due != NULL ? task->due : "");
    else if (row->due_today)
        detail_pushf(out, GIZA_UI_ROLE_ACCENT, "Due today");
    detail_pushf(out, GIZA_UI_ROLE_DIM, "Age: %lld days%s",
                 (long long)row->age_days,
                 row->stale ? " (stale)" : "");
    if (task->resume_note != NULL)
        detail_pushf(out, GIZA_UI_ROLE_NORMAL, "Resume: %s",
                     task->resume_note);
    if (task->billable || task->visibility == GIZA_VISIBILITY_CLIENT)
        detail_pushf(out, GIZA_UI_ROLE_DIM, "Visibility: %s%s",
                     giza_visibility_to_str(task->visibility),
                     task->billable ? "  Billable: yes" : "");

    {
        size_t entry_count = 0;
        size_t stopped_count = 0;
        int64_t total_seconds = 0;
        size_t i;

        for (i = 0; i < ws->time_entries_len; i++) {
            const giza_time_entry_t *te = &ws->time_entries[i];
            char dur[32];
            int64_t secs;

            if (te->task_id == NULL || strcmp(te->task_id, task->id) != 0) {
                continue;
            }
            entry_count++;
            secs = giza_time_entry_seconds(te, NULL);
            if (secs >= 0) {
                stopped_count++;
                total_seconds += secs;
                giza_time_format_duration(secs, dur, sizeof(dur));
                detail_pushf(out, GIZA_UI_ROLE_NORMAL,
                             "Time: %s %s..%s (%s) rev%d", te->id, te->start,
                             te->end, dur, te->revision);
            } else {
                detail_pushf(out, GIZA_UI_ROLE_ACCENT,
                             "Time: %s %s..running rev%d", te->id, te->start,
                             te->revision);
            }
        }
        if (entry_count > 0) {
            char dur[32];

            giza_time_format_duration(total_seconds, dur, sizeof(dur));
            detail_pushf(out, GIZA_UI_ROLE_DIM, "Time total: %s (%zu entries)",
                         dur, stopped_count);
        }
    }

    detail_push(out, "", GIZA_UI_ROLE_NORMAL);
    if (task->body == NULL || task->body_len == 0) {
        detail_push(out, "(no body)", GIZA_UI_ROLE_DIM);
    } else {
        const char *p = task->body;
        const char *end = task->body + task->body_len;
        while (p < end) {
            const char *nl = memchr(p, '\n', (size_t)(end - p));
            const char *line_end = nl != NULL ? nl : end;
            char *line = xstrndup(p, (size_t)(line_end - p));
            if (line == NULL) break;
            detail_push(out, line, GIZA_UI_ROLE_NORMAL);
            free(line);
            if (nl == NULL) break;
            p = nl + 1;
        }
    }
    for (size_t i = 0; i < task->unknown_fields.len; i++) {
        detail_pushf(out, GIZA_UI_ROLE_DIM, "%s: %s",
                     task->unknown_fields.items[i].key,
                     task->unknown_fields.items[i].value);
    }
}

bool giza_ui_wip_warning(const giza_workspace_t *ws,
                         const giza_project_t *project,
                         char *buf, size_t cap)
{
    giza_wip_status_t wip;
    const char *who = "overall";

    if (ws == NULL || buf == NULL || cap == 0) return false;
    wip = giza_query_wip(ws);
    if (project != NULL) {
        size_t doing = 0;
        int limit = project->wip_limit >= 0 ? project->wip_limit
                                            : ws->default_wip_limit;
        for (size_t i = 0; i < ws->tasks_len; i++) {
            const giza_task_t *task = &ws->tasks[i];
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
    if (!wip.exceeded) {
        buf[0] = '\0';
        return false;
    }
    snprintf(buf, cap, "Warning: %s WIP limit %d exceeded (%zu doing)",
             who, wip.limit, wip.count);
    return true;
}

void giza_ui_task_cells(const giza_task_row_t *row,
                        char cells[5][192],
                        giza_ui_role_t *role_out)
{
    const giza_task_t *task = row->task;
    snprintf(cells[0], 192, "%s", task->id);
    snprintf(cells[1], 192, "%s", giza_task_state_to_str(task->state));
    snprintf(cells[2], 192, "%s",
             row->project != NULL && row->project->slug != NULL
                 ? row->project->slug : "-");
    snprintf(cells[3], 192, "%s", task->due != NULL ? task->due : "-");
    snprintf(cells[4], 192, "%s", task->title != NULL ? task->title : "");
    if (role_out != NULL) {
        if (row->overdue) *role_out = GIZA_UI_ROLE_WARNING;
        else if (row->due_today) *role_out = GIZA_UI_ROLE_ACCENT;
        else if (row->stale) *role_out = GIZA_UI_ROLE_DIM;
        else *role_out = GIZA_UI_ROLE_NORMAL;
    }
}

void giza_ui_project_cells(const giza_project_row_t *row,
                           char cells[6][192],
                           giza_ui_role_t *role_out)
{
    const giza_project_t *project = row->project;
    snprintf(cells[0], 192, "%s",
             project->slug != NULL ? project->slug : project->id);
    snprintf(cells[1], 192, "%s", giza_project_status_to_str(project->status));
    snprintf(cells[2], 192, "%zu", row->open_count);
    snprintf(cells[3], 192, "%zu", row->doing_count);
    snprintf(cells[4], 192, "%zu", row->waiting_count);
    snprintf(cells[5], 192, "%s", project->name != NULL ? project->name : "");
    if (role_out != NULL)
        *role_out = row->wip.exceeded ? GIZA_UI_ROLE_WARNING
                                      : GIZA_UI_ROLE_NORMAL;
}

giza_project_t *giza_ui_task_project(giza_workspace_t *ws,
                                     const giza_task_t *task)
{
    if (ws == NULL || task == NULL || task->project_id == NULL) return NULL;
    return giza_workspace_find_project(ws, task->project_id);
}

bool giza_ui_task_editable(const giza_task_t *task, const char *what,
                           char *errbuf, size_t errcap)
{
    if (task == NULL) {
        if (errbuf != NULL && errcap > 0)
            snprintf(errbuf, errcap, "no task selected");
        return false;
    }
    if (task->read_only || task->format_version > GIZA_FORMAT_VERSION) {
        if (errbuf != NULL && errcap > 0)
            snprintf(errbuf, errcap, "%s: %s uses a newer format; read-only",
                     what != NULL ? what : "edit", task->id);
        return false;
    }
    return true;
}

void giza_ui_edit_free(giza_ui_edit_fields_t *f)
{
    if (f == NULL) return;
    free(f->state);
    free(f->project);
    free(f->priority);
    free(f->scheduled);
    free(f->due);
    free(f->wait_until);
    free(f->waiting_on);
    free(f->resume);
    free(f->tags);
    free(f->milestone);
    free(f->repeat);
    memset(f, 0, sizeof(*f));
}

bool giza_ui_edit_seed(const giza_workspace_t *ws,
                       const giza_task_t *task,
                       giza_ui_edit_fields_t *out)
{
    const giza_project_t *project = NULL;
    const char *slug = "";

    memset(out, 0, sizeof(*out));
    if (ws == NULL || task == NULL) return false;
    if (task->project_id != NULL)
        project = giza_workspace_find_project_const(ws, task->project_id);
    if (project != NULL && project->slug != NULL) slug = project->slug;
    else if (task->project_id != NULL) slug = task->project_id;

    out->state = xstrdup(giza_task_state_to_str(task->state));
    out->project = xstrdup(slug);
    out->priority = xstrdup(giza_priority_to_str(task->priority));
    out->scheduled = xstrdup(task->scheduled);
    out->due = xstrdup(task->due);
    out->wait_until = xstrdup(task->wait_until);
    out->waiting_on = xstrdup(task->waiting_on);
    out->resume = xstrdup(task->resume_note);
    out->tags = giza_ui_join_tags(task);
    out->milestone = xstrdup(task->milestone_id);
    out->repeat = xstrdup("");
    if (task->repeat.mode != GIZA_REPEAT_NONE) {
        char rule[32];

        if (giza_repeat_to_str(&task->repeat, rule, sizeof(rule)) >= 0) {
            free(out->repeat);
            out->repeat = xstrdup(rule);
        }
    }
    if (out->state == NULL || out->project == NULL || out->priority == NULL) {
        giza_ui_edit_free(out);
        return false;
    }
    return true;
}

bool giza_ui_apply_edit_ex(giza_workspace_t *ws, giza_task_t *task,
                           const giza_ui_edit_fields_t *f,
                           char *errbuf, size_t errcap,
                           char successor_id[32])
{
    giza_task_state_t state;
    giza_priority_t priority;
    const giza_project_t *project = NULL;
    const giza_milestone_t *milestone = NULL;
    giza_repeat_t repeat;
    giza_repeat_t old_repeat;
    char *old_scheduled = NULL;
    char *old_due = NULL;
    giza_str_list_t tags;
    char now[21];
    char today[11];

    if (ws == NULL || task == NULL || f == NULL) {
        if (errbuf != NULL && errcap > 0)
            snprintf(errbuf, errcap, "edit failed: task not found");
        return false;
    }
    if (!giza_ui_task_editable(task, "edit", errbuf, errcap))
        return false;
    if (!giza_task_state_from_str(f->state != NULL ? f->state : "", &state)) {
        if (errbuf != NULL && errcap > 0)
            snprintf(errbuf, errcap, "edit failed: invalid state '%s'",
                     f->state != NULL ? f->state : "");
        return false;
    }
    if (f->project != NULL && f->project[0] != '\0') {
        project = giza_workspace_resolve_project_const(ws, f->project);
        if (project == NULL) {
            if (errbuf != NULL && errcap > 0)
                snprintf(errbuf, errcap, "edit failed: project '%s' not found",
                         f->project);
            return false;
        }
    }
    if (!giza_priority_from_str(f->priority != NULL ? f->priority : "",
                                &priority)) {
        if (errbuf != NULL && errcap > 0)
            snprintf(errbuf, errcap, "edit failed: invalid priority '%s'",
                     f->priority != NULL ? f->priority : "");
        return false;
    }
    if (f->milestone != NULL && f->milestone[0] != '\0') {
        milestone = giza_workspace_find_milestone_const(ws, f->milestone);
        if (milestone == NULL) {
            if (errbuf != NULL && errcap > 0)
                snprintf(errbuf, errcap, "edit failed: milestone '%s' not found",
                         f->milestone);
            return false;
        }
    }
    memset(&repeat, 0, sizeof(repeat));
    if (f->repeat != NULL && f->repeat[0] != '\0' &&
        !giza_repeat_from_str(f->repeat, &repeat)) {
        if (errbuf != NULL && errcap > 0)
            snprintf(errbuf, errcap, "edit failed: invalid repeat rule '%s' "
                     "(want e.g. 'fixed 1mo' or 'after-done 7d')", f->repeat);
        return false;
    }
    if (state == GIZA_TASK_DONE && giza_task_is_open(task) &&
        repeat.mode != GIZA_REPEAT_NONE &&
        (f->scheduled == NULL || f->scheduled[0] == '\0') &&
        (f->due == NULL || f->due[0] == '\0')) {
        if (errbuf != NULL && errcap > 0)
            snprintf(errbuf, errcap, "edit failed: a recurring task needs "
                     "a scheduled or due date to complete");
        return false;
    }
    if ((f->scheduled != NULL && f->scheduled[0] != '\0' &&
         !giza_valid_date(f->scheduled)) ||
        (f->due != NULL && f->due[0] != '\0' && !giza_valid_date(f->due)) ||
        (f->wait_until != NULL && f->wait_until[0] != '\0' &&
         !giza_valid_date(f->wait_until))) {
        if (errbuf != NULL && errcap > 0)
            snprintf(errbuf, errcap, "edit failed: dates must be YYYY-MM-DD");
        return false;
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
                if (errbuf != NULL && errcap > 0)
                    snprintf(errbuf, errcap, "edit failed: out of memory");
                return false;
            }
            if (comma == NULL) break;
            p = comma + 1;
        }
    }
    if (giza_now_utc(now) != GIZA_OK) {
        giza_str_list_free(&tags);
        if (errbuf != NULL && errcap > 0)
            snprintf(errbuf, errcap, "edit failed: cannot read current time");
        return false;
    }

    /* Apply only after all validation succeeded. */
    old_scheduled = xstrdup(task->scheduled);
    old_due = xstrdup(task->due);
    old_repeat = task->repeat;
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
    giza_set_str(&task->milestone_id,
                 milestone != NULL ? milestone->id : NULL);
    task->repeat = repeat;
    /* Re-anchor only when the rule or its dates actually changed, so
     * editing an unrelated field never drifts a clamped successor. */
    if (old_repeat.mode != repeat.mode ||
        old_repeat.count != repeat.count ||
        old_repeat.unit != repeat.unit ||
        !str_eq(old_scheduled, task->scheduled) ||
        !str_eq(old_due, task->due)) {
        (void)giza_task_refresh_repeat_anchor(task);
    }
    free(old_scheduled);
    free(old_due);
    if (successor_id != NULL) {
        successor_id[0] = '\0';
    }
    if (state == GIZA_TASK_DONE) {
        char tid[32];

        snprintf(tid, sizeof(tid), "%s", task->id != NULL ? task->id : "");
        if (giza_today_local(today) != GIZA_OK) {
            memcpy(today, now, 10);
            today[10] = '\0';
        }
        if (giza_task_complete_with_recurrence(ws, task, now, today,
                                               successor_id) != GIZA_OK) {
            if (errbuf != NULL && errcap > 0)
                snprintf(errbuf, errcap, "edit failed: cannot complete task");
            return false;
        }
        /* Spawning may have reallocated ws->tasks; re-find before use. */
        task = giza_workspace_find_task(ws, tid);
        if (task == NULL) {
            return false;
        }
    } else {
        giza_task_set_state(task, state, now);
    }
    task->dirty = true;
    return true;
}

bool giza_ui_apply_edit(giza_workspace_t *ws, giza_task_t *task,
                        const giza_ui_edit_fields_t *f,
                        char *errbuf, size_t errcap)
{
    return giza_ui_apply_edit_ex(ws, task, f, errbuf, errcap, NULL);
}
