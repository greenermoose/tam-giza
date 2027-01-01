#include "giza_model.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <tam.h>

const char *giza_err_str(giza_err_t err) {
    switch (err) {
    case GIZA_OK:
        return "ok";
    case GIZA_ERR_INVALID:
        return "invalid argument";
    case GIZA_ERR_NOMEM:
        return "out of memory";
    case GIZA_ERR_IO:
        return "I/O error";
    case GIZA_ERR_PARSE:
        return "parse error";
    case GIZA_ERR_CONFLICT:
        return "external edit conflict";
    case GIZA_ERR_CYCLE:
        return "dependency cycle";
    case GIZA_ERR_DUPLICATE:
        return "duplicate identifier";
    case GIZA_ERR_NOT_FOUND:
        return "not found";
    case GIZA_ERR_UNSUPPORTED_FORMAT:
        return "unsupported newer format version";
    }
    return "unknown error";
}

const char *giza_project_status_to_str(giza_project_status_t status) {
    switch (status) {
    case GIZA_PROJECT_ACTIVE:
        return "active";
    case GIZA_PROJECT_PAUSED:
        return "paused";
    case GIZA_PROJECT_DONE:
        return "done";
    case GIZA_PROJECT_ARCHIVED:
        return "archived";
    }
    return "active";
}

bool giza_project_status_from_str(const char *s, giza_project_status_t *out) {
    if (s == NULL || out == NULL) {
        return false;
    }
    if (strcmp(s, "active") == 0) {
        *out = GIZA_PROJECT_ACTIVE;
        return true;
    }
    if (strcmp(s, "paused") == 0) {
        *out = GIZA_PROJECT_PAUSED;
        return true;
    }
    if (strcmp(s, "done") == 0) {
        *out = GIZA_PROJECT_DONE;
        return true;
    }
    if (strcmp(s, "archived") == 0) {
        *out = GIZA_PROJECT_ARCHIVED;
        return true;
    }
    return false;
}

const char *giza_task_state_to_str(giza_task_state_t state) {
    switch (state) {
    case GIZA_TASK_INBOX:
        return "inbox";
    case GIZA_TASK_NEXT:
        return "next";
    case GIZA_TASK_DOING:
        return "doing";
    case GIZA_TASK_WAITING:
        return "waiting";
    case GIZA_TASK_SOMEDAY:
        return "someday";
    case GIZA_TASK_DONE:
        return "done";
    case GIZA_TASK_CANCELLED:
        return "cancelled";
    }
    return "inbox";
}

bool giza_task_state_from_str(const char *s, giza_task_state_t *out) {
    if (s == NULL || out == NULL) {
        return false;
    }
    if (strcmp(s, "inbox") == 0) {
        *out = GIZA_TASK_INBOX;
        return true;
    }
    if (strcmp(s, "next") == 0) {
        *out = GIZA_TASK_NEXT;
        return true;
    }
    if (strcmp(s, "doing") == 0) {
        *out = GIZA_TASK_DOING;
        return true;
    }
    if (strcmp(s, "waiting") == 0) {
        *out = GIZA_TASK_WAITING;
        return true;
    }
    if (strcmp(s, "someday") == 0) {
        *out = GIZA_TASK_SOMEDAY;
        return true;
    }
    if (strcmp(s, "done") == 0) {
        *out = GIZA_TASK_DONE;
        return true;
    }
    if (strcmp(s, "cancelled") == 0) {
        *out = GIZA_TASK_CANCELLED;
        return true;
    }
    return false;
}

const char *giza_priority_to_str(giza_priority_t prio) {
    switch (prio) {
    case GIZA_PRIORITY_NONE:
        return "none";
    case GIZA_PRIORITY_LOW:
        return "low";
    case GIZA_PRIORITY_MEDIUM:
        return "medium";
    case GIZA_PRIORITY_HIGH:
        return "high";
    }
    return "none";
}

bool giza_priority_from_str(const char *s, giza_priority_t *out) {
    if (s == NULL || out == NULL) {
        return false;
    }
    if (strcmp(s, "none") == 0) {
        *out = GIZA_PRIORITY_NONE;
        return true;
    }
    if (strcmp(s, "low") == 0) {
        *out = GIZA_PRIORITY_LOW;
        return true;
    }
    if (strcmp(s, "medium") == 0) {
        *out = GIZA_PRIORITY_MEDIUM;
        return true;
    }
    if (strcmp(s, "high") == 0) {
        *out = GIZA_PRIORITY_HIGH;
        return true;
    }
    return false;
}

const char *giza_visibility_to_str(giza_visibility_t vis) {
    switch (vis) {
    case GIZA_VISIBILITY_PRIVATE:
        return "private";
    case GIZA_VISIBILITY_CLIENT:
        return "client";
    }
    return "private";
}

bool giza_visibility_from_str(const char *s, giza_visibility_t *out) {
    if (s == NULL || out == NULL) {
        return false;
    }
    if (strcmp(s, "private") == 0) {
        *out = GIZA_VISIBILITY_PRIVATE;
        return true;
    }
    if (strcmp(s, "client") == 0) {
        *out = GIZA_VISIBILITY_CLIENT;
        return true;
    }
    return false;
}

const char *giza_milestone_status_to_str(giza_milestone_status_t status) {
    switch (status) {
    case GIZA_MILESTONE_OPEN:
        return "open";
    case GIZA_MILESTONE_DONE:
        return "done";
    case GIZA_MILESTONE_DROPPED:
        return "dropped";
    }
    return "open";
}

bool giza_repeat_from_str(const char *s, giza_repeat_t *out) {
    giza_repeat_mode_t mode;
    const char *p;
    long count = 0;
    char unit;

    if (s == NULL || out == NULL) {
        return false;
    }
    memset(out, 0, sizeof *out);
    if (strncmp(s, "fixed ", 6) == 0) {
        mode = GIZA_REPEAT_FIXED;
        p = s + 6;
    } else if (strncmp(s, "after-done ", 11) == 0) {
        mode = GIZA_REPEAT_AFTER_DONE;
        p = s + 11;
    } else {
        return false;
    }
    if (*p < '1' || *p > '9') {
        return false;
    }
    while (*p >= '0' && *p <= '9') {
        count = count * 10 + (*p - '0');
        if (count > 9999) {
            return false;
        }
        p++;
    }
    if (strcmp(p, "d") == 0) {
        unit = 'd';
    } else if (strcmp(p, "w") == 0) {
        unit = 'w';
    } else if (strcmp(p, "mo") == 0) {
        unit = 'm';
    } else {
        return false;
    }
    out->mode = mode;
    out->count = (int)count;
    out->unit = unit;
    return true;
}

int giza_repeat_to_str(const giza_repeat_t *repeat, char *buf, size_t cap) {
    const char *mode;

    if (repeat == NULL || buf == NULL || cap == 0 ||
        repeat->mode == GIZA_REPEAT_NONE || repeat->count < 1) {
        return -1;
    }
    mode = (repeat->mode == GIZA_REPEAT_FIXED) ? "fixed" : "after-done";
    if (repeat->unit == 'm') {
        return snprintf(buf, cap, "%s %dmo", mode, repeat->count);
    }
    if (repeat->unit != 'd' && repeat->unit != 'w') {
        return -1;
    }
    return snprintf(buf, cap, "%s %d%c", mode, repeat->count, repeat->unit);
}

bool giza_milestone_status_from_str(const char *s, giza_milestone_status_t *out) {
    if (s == NULL || out == NULL) {
        return false;
    }
    if (strcmp(s, "open") == 0) {
        *out = GIZA_MILESTONE_OPEN;
        return true;
    }
    if (strcmp(s, "done") == 0) {
        *out = GIZA_MILESTONE_DONE;
        return true;
    }
    if (strcmp(s, "dropped") == 0) {
        *out = GIZA_MILESTONE_DROPPED;
        return true;
    }
    return false;
}

static char *dup_bytes(const char *src, size_t len) {
    size_t sz = tam_size_add(len, 1);
    char *copy;

    if (sz == SIZE_MAX) {
        return NULL;
    }
    copy = malloc(sz);
    if (copy == NULL) {
        return NULL;
    }
    if (len > 0) {
        memcpy(copy, src, len);
    }
    copy[len] = '\0';
    return copy;
}

giza_err_t giza_set_str(char **dst, const char *src) {
    char *copy = NULL;

    if (dst == NULL) {
        return GIZA_ERR_INVALID;
    }
    if (src != NULL) {
        copy = dup_bytes(src, strlen(src));
        if (copy == NULL) {
            return GIZA_ERR_NOMEM;
        }
    }
    free(*dst);
    *dst = copy;
    return GIZA_OK;
}

giza_err_t giza_set_str_len(char **dst, size_t *dst_len,
                            const char *src, size_t len) {
    char *copy = NULL;

    if (dst == NULL) {
        return GIZA_ERR_INVALID;
    }
    if (src != NULL) {
        copy = dup_bytes(src, len);
        if (copy == NULL) {
            return GIZA_ERR_NOMEM;
        }
    }
    free(*dst);
    *dst = copy;
    if (dst_len != NULL) {
        *dst_len = (src != NULL) ? len : 0;
    }
    return GIZA_OK;
}

void giza_kv_list_free(giza_kv_list_t *list) {
    size_t i;

    if (list == NULL) {
        return;
    }
    for (i = 0; i < list->len; i++) {
        free(list->items[i].key);
        free(list->items[i].value);
    }
    free(list->items);
    list->items = NULL;
    list->len = 0;
    list->cap = 0;
}

giza_err_t giza_kv_list_push(giza_kv_list_t *list,
                             const char *key, size_t key_len,
                             const char *val, size_t val_len) {
    char *kcopy;
    char *vcopy;

    if (list == NULL || key == NULL || (val == NULL && val_len > 0)) {
        return GIZA_ERR_INVALID;
    }
    if (list->len == list->cap) {
        size_t new_cap = (list->cap == 0) ? 4 : tam_size_mul(list->cap, 2);
        giza_kv_t *grown;

        if (new_cap == SIZE_MAX) {
            return GIZA_ERR_NOMEM;
        }
        grown = tam_reallocarray(list->items, new_cap, sizeof *grown);
        if (grown == NULL) {
            return GIZA_ERR_NOMEM;
        }
        list->items = grown;
        list->cap = new_cap;
    }
    kcopy = dup_bytes(key, key_len);
    if (kcopy == NULL) {
        return GIZA_ERR_NOMEM;
    }
    vcopy = dup_bytes(val ? val : "", val_len);
    if (vcopy == NULL) {
        free(kcopy);
        return GIZA_ERR_NOMEM;
    }
    list->items[list->len].key = kcopy;
    list->items[list->len].value = vcopy;
    list->len++;
    return GIZA_OK;
}

void giza_str_list_free(giza_str_list_t *list) {
    size_t i;

    if (list == NULL) {
        return;
    }
    for (i = 0; i < list->len; i++) {
        free(list->items[i]);
    }
    free(list->items);
    list->items = NULL;
    list->len = 0;
    list->cap = 0;
}

giza_err_t giza_str_list_push(giza_str_list_t *list,
                              const char *s, size_t len) {
    char *copy;

    if (list == NULL || (s == NULL && len > 0)) {
        return GIZA_ERR_INVALID;
    }
    if (list->len == list->cap) {
        size_t new_cap = (list->cap == 0) ? 4 : tam_size_mul(list->cap, 2);
        char **grown;

        if (new_cap == SIZE_MAX) {
            return GIZA_ERR_NOMEM;
        }
        grown = tam_reallocarray(list->items, new_cap, sizeof *grown);
        if (grown == NULL) {
            return GIZA_ERR_NOMEM;
        }
        list->items = grown;
        list->cap = new_cap;
    }
    copy = dup_bytes(s ? s : "", len);
    if (copy == NULL) {
        return GIZA_ERR_NOMEM;
    }
    list->items[list->len] = copy;
    list->len++;
    return GIZA_OK;
}

bool giza_str_list_contains(const giza_str_list_t *list, const char *s) {
    size_t i;

    if (list == NULL || s == NULL) {
        return false;
    }
    for (i = 0; i < list->len; i++) {
        if (strcmp(list->items[i], s) == 0) {
            return true;
        }
    }
    return false;
}

bool giza_str_list_remove(giza_str_list_t *list, const char *s) {
    size_t i;

    if (list == NULL || s == NULL) {
        return false;
    }
    for (i = 0; i < list->len; i++) {
        if (strcmp(list->items[i], s) == 0) {
            free(list->items[i]);
            if (i + 1 < list->len) {
                memmove(&list->items[i], &list->items[i + 1],
                        (list->len - i - 1) * sizeof *list->items);
            }
            list->len--;
            return true;
        }
    }
    return false;
}

void giza_project_init(giza_project_t *proj) {
    if (proj == NULL) {
        return;
    }
    memset(proj, 0, sizeof *proj);
    proj->format_version = GIZA_FORMAT_VERSION;
    proj->status = GIZA_PROJECT_ACTIVE;
    proj->wip_limit = -1;
}

void giza_project_free(giza_project_t *proj) {
    if (proj == NULL) {
        return;
    }
    free(proj->id);
    free(proj->slug);
    free(proj->name);
    free(proj->client);
    free(proj->created_at);
    free(proj->updated_at);
    giza_kv_list_free(&proj->unknown_fields);
    free(proj->notes);
    free(proj->file_path);
    memset(proj, 0, sizeof *proj);
}

void giza_task_init(giza_task_t *task) {
    if (task == NULL) {
        return;
    }
    memset(task, 0, sizeof *task);
    task->format_version = GIZA_FORMAT_VERSION;
    task->state = GIZA_TASK_INBOX;
    task->priority = GIZA_PRIORITY_NONE;
    task->visibility = GIZA_VISIBILITY_PRIVATE;
    task->billable = false;
}

void giza_task_free(giza_task_t *task) {
    if (task == NULL) {
        return;
    }
    free(task->id);
    free(task->title);
    free(task->project_id);
    free(task->scheduled);
    free(task->due);
    free(task->wait_until);
    free(task->waiting_on);
    giza_str_list_free(&task->blocked_by);
    giza_str_list_free(&task->tags);
    free(task->resume_note);
    free(task->assignee);
    free(task->milestone_id);
    free(task->repeat_anchor);
    free(task->repeat_of);
    free(task->created_at);
    free(task->updated_at);
    free(task->completed_at);
    giza_kv_list_free(&task->unknown_fields);
    free(task->body);
    free(task->file_path);
    memset(task, 0, sizeof *task);
}

void giza_milestone_init(giza_milestone_t *ms) {
    if (ms == NULL) {
        return;
    }
    memset(ms, 0, sizeof *ms);
    ms->format_version = GIZA_FORMAT_VERSION;
    ms->status = GIZA_MILESTONE_OPEN;
    ms->visibility = GIZA_VISIBILITY_PRIVATE;
}

void giza_milestone_free(giza_milestone_t *ms) {
    if (ms == NULL) {
        return;
    }
    free(ms->id);
    free(ms->project_id);
    free(ms->name);
    free(ms->baseline_date);
    free(ms->target_date);
    free(ms->condition);
    giza_kv_list_free(&ms->unknown_fields);
    free(ms->notes);
    free(ms->file_path);
    memset(ms, 0, sizeof *ms);
}

void giza_time_entry_init(giza_time_entry_t *te) {
    if (te == NULL) {
        return;
    }
    memset(te, 0, sizeof *te);
    te->revision = 1;
}

void giza_time_entry_free(giza_time_entry_t *te) {
    if (te == NULL) {
        return;
    }
    free(te->id);
    free(te->task_id);
    free(te->project_id);
    free(te->start);
    free(te->end);
    free(te->exported_at);
    free(te->note);
    memset(te, 0, sizeof *te);
}

void giza_workspace_init(giza_workspace_t *ws) {
    if (ws == NULL) {
        return;
    }
    memset(ws, 0, sizeof *ws);
    ws->format_version = GIZA_FORMAT_VERSION;
    ws->default_wip_limit = GIZA_DEFAULT_WIP_LIMIT;
    ws->stale_days = GIZA_DEFAULT_STALE_DAYS;
}

void giza_workspace_free(giza_workspace_t *ws) {
    size_t i;

    if (ws == NULL) {
        return;
    }
    free(ws->root_path);
    giza_kv_list_free(&ws->config_unknown_fields);
    for (i = 0; i < ws->projects_len; i++) {
        giza_project_free(&ws->projects[i]);
    }
    free(ws->projects);
    for (i = 0; i < ws->tasks_len; i++) {
        giza_task_free(&ws->tasks[i]);
    }
    free(ws->tasks);
    for (i = 0; i < ws->milestones_len; i++) {
        giza_milestone_free(&ws->milestones[i]);
    }
    free(ws->milestones);
    for (i = 0; i < ws->time_entries_len; i++) {
        giza_time_entry_free(&ws->time_entries[i]);
    }
    free(ws->time_entries);
    for (i = 0; i < ws->time_months_len; i++) {
        free(ws->time_months[i].month);
    }
    free(ws->time_months);
    giza_str_list_free(&ws->stray_tmps);
    giza_str_list_free(&ws->warnings);
    memset(ws, 0, sizeof *ws);
}

bool giza_valid_key(const char *s, size_t len) {
    size_t i;

    if (s == NULL || len == 0) {
        return false;
    }
    if (!(s[0] >= 'a' && s[0] <= 'z')) {
        return false;
    }
    for (i = 1; i < len; i++) {
        char c = s[i];

        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) {
            return false;
        }
    }
    return true;
}

bool giza_valid_slug(const char *s) {
    size_t i;

    if (s == NULL || s[0] == '\0') {
        return false;
    }
    for (i = 0; s[i] != '\0'; i++) {
        char c = s[i];

        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) {
            return false;
        }
    }
    return true;
}

bool giza_valid_id(const char *s) {
    size_t i;

    if (s == NULL || s[0] == '\0') {
        return false;
    }
    for (i = 0; s[i] != '\0'; i++) {
        char c = s[i];

        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '-' || c == '_')) {
            return false;
        }
    }
    return true;
}

static bool parse_digits(const char *s, size_t n, int *out) {
    int v = 0;
    size_t i;

    for (i = 0; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') {
            return false;
        }
        v = v * 10 + (s[i] - '0');
    }
    *out = v;
    return true;
}

static bool is_leap_year(int year) {
    return (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
}

static int days_in_month(int year, int month) {
    static const int days[12] = {
        31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
    };

    if (month < 1 || month > 12) {
        return 0;
    }
    if (month == 2 && is_leap_year(year)) {
        return 29;
    }
    return days[month - 1];
}

static bool valid_date_prefix(const char *s) {
    int year, month, day;

    if (s[4] != '-' || s[7] != '-') {
        return false;
    }
    if (!parse_digits(s, 4, &year) ||
        !parse_digits(s + 5, 2, &month) ||
        !parse_digits(s + 8, 2, &day)) {
        return false;
    }
    if (month < 1 || month > 12) {
        return false;
    }
    if (day < 1 || day > days_in_month(year, month)) {
        return false;
    }
    return true;
}

bool giza_valid_date(const char *s) {
    if (s == NULL || strlen(s) != 10) {
        return false;
    }
    return valid_date_prefix(s);
}

bool giza_valid_timestamp(const char *s) {
    int hour, min, sec;

    if (s == NULL || strlen(s) != 20) {
        return false;
    }
    if (!valid_date_prefix(s)) {
        return false;
    }
    if (s[10] != 'T' || s[13] != ':' || s[16] != ':' || s[19] != 'Z') {
        return false;
    }
    if (!parse_digits(s + 11, 2, &hour) ||
        !parse_digits(s + 14, 2, &min) ||
        !parse_digits(s + 17, 2, &sec)) {
        return false;
    }
    if (hour < 0 || hour > 23 || min < 0 || min > 59 || sec < 0 || sec > 59) {
        return false;
    }
    return true;
}

bool giza_time_month_of(const char *ts, char buf[8]) {
    if (!giza_valid_timestamp(ts) || buf == NULL) {
        return false;
    }
    memcpy(buf, ts, 7);
    buf[7] = '\0';
    return true;
}

bool giza_valid_time_month(const char *month) {
    int year = 0;
    int mon = 0;

    if (month == NULL || strlen(month) != 7 || month[4] != '-') {
        return false;
    }
    if (!parse_digits(month, 4, &year) ||
        !parse_digits(month + 5, 2, &mon)) {
        return false;
    }
    return mon >= 1 && mon <= 12;
}

giza_err_t giza_now_utc(char buf[21]) {
    time_t now;
    struct tm tm_utc;
    int n;

    if (buf == NULL) {
        return GIZA_ERR_INVALID;
    }
    now = time(NULL);
    if (now == (time_t)-1 || gmtime_r(&now, &tm_utc) == NULL) {
        return GIZA_ERR_IO;
    }
    n = snprintf(buf, 21, "%04d-%02d-%02dT%02d:%02d:%02dZ",
                 tm_utc.tm_year + 1900, tm_utc.tm_mon + 1, tm_utc.tm_mday,
                 tm_utc.tm_hour, tm_utc.tm_min, tm_utc.tm_sec);
    if (n != 20) {
        return GIZA_ERR_IO;
    }
    return GIZA_OK;
}

giza_project_t *giza_workspace_find_project(giza_workspace_t *ws,
                                            const char *id) {
    size_t i;

    if (ws == NULL || id == NULL) {
        return NULL;
    }
    for (i = 0; i < ws->projects_len; i++) {
        if (ws->projects[i].id != NULL && strcmp(ws->projects[i].id, id) == 0) {
            return &ws->projects[i];
        }
    }
    return NULL;
}

const giza_project_t *giza_workspace_find_project_const(
    const giza_workspace_t *ws, const char *id) {
    size_t i;

    if (ws == NULL || id == NULL) {
        return NULL;
    }
    for (i = 0; i < ws->projects_len; i++) {
        if (ws->projects[i].id != NULL && strcmp(ws->projects[i].id, id) == 0) {
            return &ws->projects[i];
        }
    }
    return NULL;
}

giza_project_t *giza_workspace_find_project_by_slug(giza_workspace_t *ws,
                                                    const char *slug) {
    size_t i;

    if (ws == NULL || slug == NULL) {
        return NULL;
    }
    for (i = 0; i < ws->projects_len; i++) {
        if (ws->projects[i].slug != NULL &&
            strcmp(ws->projects[i].slug, slug) == 0) {
            return &ws->projects[i];
        }
    }
    return NULL;
}

giza_task_t *giza_workspace_find_task(giza_workspace_t *ws, const char *id) {
    size_t i;

    if (ws == NULL || id == NULL) {
        return NULL;
    }
    for (i = 0; i < ws->tasks_len; i++) {
        if (ws->tasks[i].id != NULL && strcmp(ws->tasks[i].id, id) == 0) {
            return &ws->tasks[i];
        }
    }
    return NULL;
}

const giza_task_t *giza_workspace_find_task_const(const giza_workspace_t *ws,
                                                  const char *id) {
    size_t i;

    if (ws == NULL || id == NULL) {
        return NULL;
    }
    for (i = 0; i < ws->tasks_len; i++) {
        if (ws->tasks[i].id != NULL && strcmp(ws->tasks[i].id, id) == 0) {
            return &ws->tasks[i];
        }
    }
    return NULL;
}

giza_err_t giza_workspace_add_project(giza_workspace_t *ws,
                                      giza_project_t *proj,
                                      giza_project_t **out) {
    if (ws == NULL || proj == NULL || proj->id == NULL || proj->slug == NULL) {
        return GIZA_ERR_INVALID;
    }
    if (!giza_valid_id(proj->id) || !giza_valid_slug(proj->slug)) {
        return GIZA_ERR_INVALID;
    }
    if (giza_workspace_find_project(ws, proj->id) != NULL ||
        giza_workspace_find_project_by_slug(ws, proj->slug) != NULL) {
        return GIZA_ERR_DUPLICATE;
    }
    if (ws->projects_len == ws->projects_cap) {
        size_t new_cap = (ws->projects_cap == 0) ? 8 : tam_size_mul(ws->projects_cap, 2);
        giza_project_t *grown;

        if (new_cap == SIZE_MAX) {
            return GIZA_ERR_NOMEM;
        }
        grown = tam_reallocarray(ws->projects, new_cap, sizeof *grown);
        if (grown == NULL) {
            return GIZA_ERR_NOMEM;
        }
        ws->projects = grown;
        ws->projects_cap = new_cap;
    }
    ws->projects[ws->projects_len] = *proj;
    memset(proj, 0, sizeof *proj);
    if (out != NULL) {
        *out = &ws->projects[ws->projects_len];
    }
    ws->projects_len++;
    return GIZA_OK;
}

giza_err_t giza_workspace_add_task(giza_workspace_t *ws,
                                   giza_task_t *task,
                                   giza_task_t **out) {
    if (ws == NULL || task == NULL || task->id == NULL || task->title == NULL) {
        return GIZA_ERR_INVALID;
    }
    if (!giza_valid_id(task->id) || task->title[0] == '\0') {
        return GIZA_ERR_INVALID;
    }
    if (giza_workspace_find_task(ws, task->id) != NULL) {
        return GIZA_ERR_DUPLICATE;
    }
    if (ws->tasks_len == ws->tasks_cap) {
        size_t new_cap = (ws->tasks_cap == 0) ? 16 : tam_size_mul(ws->tasks_cap, 2);
        giza_task_t *grown;

        if (new_cap == SIZE_MAX) {
            return GIZA_ERR_NOMEM;
        }
        grown = tam_reallocarray(ws->tasks, new_cap, sizeof *grown);
        if (grown == NULL) {
            return GIZA_ERR_NOMEM;
        }
        ws->tasks = grown;
        ws->tasks_cap = new_cap;
    }
    ws->tasks[ws->tasks_len] = *task;
    memset(task, 0, sizeof *task);
    if (out != NULL) {
        *out = &ws->tasks[ws->tasks_len];
    }
    ws->tasks_len++;
    return GIZA_OK;
}

giza_milestone_t *giza_workspace_find_milestone(giza_workspace_t *ws,
                                                const char *id) {
    size_t i;

    if (ws == NULL || id == NULL) {
        return NULL;
    }
    for (i = 0; i < ws->milestones_len; i++) {
        if (ws->milestones[i].id != NULL &&
            strcmp(ws->milestones[i].id, id) == 0) {
            return &ws->milestones[i];
        }
    }
    return NULL;
}

const giza_milestone_t *giza_workspace_find_milestone_const(
    const giza_workspace_t *ws, const char *id) {
    size_t i;

    if (ws == NULL || id == NULL) {
        return NULL;
    }
    for (i = 0; i < ws->milestones_len; i++) {
        if (ws->milestones[i].id != NULL &&
            strcmp(ws->milestones[i].id, id) == 0) {
            return &ws->milestones[i];
        }
    }
    return NULL;
}

giza_err_t giza_workspace_add_milestone(giza_workspace_t *ws,
                                        giza_milestone_t *ms,
                                        giza_milestone_t **out) {
    if (ws == NULL || ms == NULL || ms->id == NULL || ms->name == NULL ||
        ms->name[0] == '\0') {
        return GIZA_ERR_INVALID;
    }
    if (!giza_valid_id(ms->id)) {
        return GIZA_ERR_INVALID;
    }
    if (giza_workspace_find_milestone(ws, ms->id) != NULL) {
        return GIZA_ERR_DUPLICATE;
    }
    if (ws->milestones_len == ws->milestones_cap) {
        size_t new_cap = (ws->milestones_cap == 0) ? 8 : tam_size_mul(ws->milestones_cap, 2);
        giza_milestone_t *grown;

        if (new_cap == SIZE_MAX) {
            return GIZA_ERR_NOMEM;
        }
        grown = tam_reallocarray(ws->milestones, new_cap, sizeof *grown);
        if (grown == NULL) {
            return GIZA_ERR_NOMEM;
        }
        ws->milestones = grown;
        ws->milestones_cap = new_cap;
    }
    ws->milestones[ws->milestones_len] = *ms;
    memset(ms, 0, sizeof *ms);
    if (out != NULL) {
        *out = &ws->milestones[ws->milestones_len];
    }
    ws->milestones_len++;
    return GIZA_OK;
}

giza_time_entry_t *giza_workspace_find_time_entry(giza_workspace_t *ws,
                                                  const char *id) {
    size_t i;

    if (ws == NULL || id == NULL) {
        return NULL;
    }
    for (i = 0; i < ws->time_entries_len; i++) {
        if (ws->time_entries[i].id != NULL &&
            strcmp(ws->time_entries[i].id, id) == 0) {
            return &ws->time_entries[i];
        }
    }
    return NULL;
}

const giza_time_entry_t *giza_workspace_find_time_entry_const(
    const giza_workspace_t *ws, const char *id) {
    size_t i;

    if (ws == NULL || id == NULL) {
        return NULL;
    }
    for (i = 0; i < ws->time_entries_len; i++) {
        if (ws->time_entries[i].id != NULL &&
            strcmp(ws->time_entries[i].id, id) == 0) {
            return &ws->time_entries[i];
        }
    }
    return NULL;
}

giza_err_t giza_workspace_time_touch_month(giza_workspace_t *ws,
                                           const char *month) {
    size_t i;

    if (ws == NULL || !giza_valid_time_month(month)) {
        return GIZA_ERR_INVALID;
    }
    for (i = 0; i < ws->time_months_len; i++) {
        if (strcmp(ws->time_months[i].month, month) == 0) {
            ws->time_months[i].dirty = true;
            return GIZA_OK;
        }
    }
    if (ws->time_months_len == ws->time_months_cap) {
        size_t new_cap = (ws->time_months_cap == 0)
                             ? 4
                             : tam_size_mul(ws->time_months_cap, 2);
        giza_time_month_t *grown;

        if (new_cap == SIZE_MAX) {
            return GIZA_ERR_NOMEM;
        }
        grown = tam_reallocarray(ws->time_months, new_cap, sizeof *grown);
        if (grown == NULL) {
            return GIZA_ERR_NOMEM;
        }
        ws->time_months = grown;
        ws->time_months_cap = new_cap;
    }
    ws->time_months[ws->time_months_len].month = strdup(month);
    if (ws->time_months[ws->time_months_len].month == NULL) {
        return GIZA_ERR_NOMEM;
    }
    ws->time_months[ws->time_months_len].disk_hash = 0;
    ws->time_months[ws->time_months_len].dirty = true;
    ws->time_months_len++;
    return GIZA_OK;
}

giza_err_t giza_workspace_add_time_entry(giza_workspace_t *ws,
                                         giza_time_entry_t *te,
                                         giza_time_entry_t **out) {
    char month[8];
    giza_err_t err;

    if (ws == NULL || te == NULL || te->id == NULL || te->start == NULL) {
        return GIZA_ERR_INVALID;
    }
    if (!giza_valid_id(te->id) || !giza_valid_timestamp(te->start) ||
        (te->end != NULL && !giza_valid_timestamp(te->end)) ||
        (te->task_id != NULL && te->task_id[0] != '\0' &&
         !giza_valid_id(te->task_id)) ||
        (te->project_id != NULL && te->project_id[0] != '\0' &&
         !giza_valid_id(te->project_id)) ||
        te->revision < 1) {
        return GIZA_ERR_INVALID;
    }
    if (te->end != NULL && strcmp(te->end, te->start) < 0) {
        return GIZA_ERR_INVALID;
    }
    if (giza_workspace_find_time_entry(ws, te->id) != NULL) {
        return GIZA_ERR_DUPLICATE;
    }
    if (!giza_time_month_of(te->start, month)) {
        return GIZA_ERR_INVALID;
    }
    if (ws->time_entries_len == ws->time_entries_cap) {
        size_t new_cap = (ws->time_entries_cap == 0)
                             ? 8
                             : tam_size_mul(ws->time_entries_cap, 2);
        giza_time_entry_t *grown;

        if (new_cap == SIZE_MAX) {
            return GIZA_ERR_NOMEM;
        }
        grown = tam_reallocarray(ws->time_entries, new_cap, sizeof *grown);
        if (grown == NULL) {
            return GIZA_ERR_NOMEM;
        }
        ws->time_entries = grown;
        ws->time_entries_cap = new_cap;
    }
    ws->time_entries[ws->time_entries_len] = *te;
    memset(te, 0, sizeof *te);
    if (out != NULL) {
        *out = &ws->time_entries[ws->time_entries_len];
    }
    ws->time_entries_len++;
    err = giza_workspace_time_touch_month(ws, month);
    return err;
}

giza_err_t giza_task_set_state(giza_task_t *task, giza_task_state_t state,
                               const char *now_utc) {
    giza_err_t err;

    if (task == NULL || now_utc == NULL || !giza_valid_timestamp(now_utc)) {
        return GIZA_ERR_INVALID;
    }
    if (state == GIZA_TASK_DONE || state == GIZA_TASK_CANCELLED) {
        if (task->state != GIZA_TASK_DONE && task->state != GIZA_TASK_CANCELLED) {
            err = giza_set_str(&task->completed_at, now_utc);
            if (err != GIZA_OK) {
                return err;
            }
        }
    } else {
        free(task->completed_at);
        task->completed_at = NULL;
    }
    err = giza_set_str(&task->updated_at, now_utc);
    if (err != GIZA_OK) {
        return err;
    }
    task->state = state;
    task->dirty = true;
    return GIZA_OK;
}

static ptrdiff_t task_index_by_id(const giza_workspace_t *ws, const char *id) {
    size_t i;

    if (ws == NULL || id == NULL) {
        return -1;
    }
    for (i = 0; i < ws->tasks_len; i++) {
        if (ws->tasks[i].id != NULL && strcmp(ws->tasks[i].id, id) == 0) {
            return (ptrdiff_t)i;
        }
    }
    return -1;
}

bool giza_workspace_would_cycle(const giza_workspace_t *ws,
                                const char *task_id,
                                const char *blocker_id) {
    size_t n;
    uint8_t *visited;
    size_t *stack;
    size_t sp = 0;
    ptrdiff_t start_idx;
    bool cycle = false;

    if (ws == NULL || task_id == NULL || blocker_id == NULL) {
        return false;
    }
    if (strcmp(task_id, blocker_id) == 0) {
        return true;
    }
    n = ws->tasks_len;
    if (n == 0) {
        return false;
    }
    start_idx = task_index_by_id(ws, blocker_id);
    if (start_idx < 0) {
        return false;
    }

    visited = calloc(n, sizeof *visited);
    stack = tam_reallocarray(NULL, n, sizeof *stack);
    if (visited == NULL || stack == NULL) {
        free(visited);
        free(stack);
        /* Conservative on OOM: refuse the edge rather than risk a cycle. */
        return true;
    }

    visited[(size_t)start_idx] = 1;
    stack[sp++] = (size_t)start_idx;

    while (sp > 0) {
        size_t cur = stack[--sp];
        const giza_task_t *t = &ws->tasks[cur];
        size_t i;

        for (i = 0; i < t->blocked_by.len; i++) {
            const char *dep = t->blocked_by.items[i];
            ptrdiff_t dep_idx;

            if (strcmp(dep, task_id) == 0) {
                cycle = true;
                break;
            }
            dep_idx = task_index_by_id(ws, dep);
            if (dep_idx >= 0 && !visited[(size_t)dep_idx]) {
                visited[(size_t)dep_idx] = 1;
                stack[sp++] = (size_t)dep_idx;
            }
        }
        if (cycle) {
            break;
        }
    }

    free(visited);
    free(stack);
    return cycle;
}

giza_err_t giza_task_add_blocked_by(const giza_workspace_t *ws,
                                    giza_task_t *task,
                                    const char *blocker_id) {
    giza_err_t err;

    if (ws == NULL || task == NULL || task->id == NULL ||
        blocker_id == NULL || !giza_valid_id(blocker_id)) {
        return GIZA_ERR_INVALID;
    }
    if (giza_str_list_contains(&task->blocked_by, blocker_id)) {
        return GIZA_OK;
    }
    if (giza_workspace_would_cycle(ws, task->id, blocker_id)) {
        return GIZA_ERR_CYCLE;
    }
    err = giza_str_list_push(&task->blocked_by, blocker_id, strlen(blocker_id));
    if (err == GIZA_OK) {
        task->dirty = true;
    }
    return err;
}

/* 3-color iterative DFS (0 = unvisited, 1 = on stack, 2 = done). */
bool giza_workspace_detect_cycles(const giza_workspace_t *ws,
                                  const char **out_task_id) {
    size_t n;
    uint8_t *color;
    size_t *node_stack;
    size_t *edge_stack;
    size_t i;
    bool found = false;

    if (ws == NULL || ws->tasks_len == 0) {
        return false;
    }
    n = ws->tasks_len;
    color = calloc(n, sizeof *color);
    node_stack = tam_reallocarray(NULL, n, sizeof *node_stack);
    edge_stack = tam_reallocarray(NULL, n, sizeof *edge_stack);
    if (color == NULL || node_stack == NULL || edge_stack == NULL) {
        free(color);
        free(node_stack);
        free(edge_stack);
        return false;
    }

    for (i = 0; i < n && !found; i++) {
        size_t sp = 0;

        if (color[i] != 0) {
            continue;
        }
        color[i] = 1;
        node_stack[sp] = i;
        edge_stack[sp] = 0;
        sp++;

        while (sp > 0 && !found) {
            size_t cur = node_stack[sp - 1];
            size_t ei = edge_stack[sp - 1];
            const giza_task_t *t = &ws->tasks[cur];

            if (ei >= t->blocked_by.len) {
                color[cur] = 2;
                sp--;
                continue;
            }
            edge_stack[sp - 1] = ei + 1;
            {
                ptrdiff_t next = task_index_by_id(ws, t->blocked_by.items[ei]);

                if (next < 0) {
                    continue;
                }
                if (color[(size_t)next] == 1) {
                    found = true;
                    if (out_task_id != NULL) {
                        *out_task_id = ws->tasks[(size_t)next].id;
                    }
                    break;
                }
                if (color[(size_t)next] == 0) {
                    color[(size_t)next] = 1;
                    node_stack[sp] = (size_t)next;
                    edge_stack[sp] = 0;
                    sp++;
                }
            }
        }
    }

    free(color);
    free(node_stack);
    free(edge_stack);
    return found;
}
