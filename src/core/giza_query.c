#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <tam.h>

#include "giza_query.h"

const char *giza_view_to_str(giza_view_t view) {
    switch (view) {
    case GIZA_VIEW_INBOX:   return "inbox";
    case GIZA_VIEW_TODAY:   return "today";
    case GIZA_VIEW_NEXT:    return "next";
    case GIZA_VIEW_WAITING: return "waiting";
    case GIZA_VIEW_STALE:   return "stale";
    case GIZA_VIEW_SEARCH:  return "search";
    case GIZA_VIEW_ALL:     return "all";
    default:                return NULL;
    }
}

bool giza_view_from_str(const char *s, giza_view_t *out) {
    if (s == NULL || out == NULL) {
        return false;
    }
    for (int v = GIZA_VIEW_INBOX; v <= GIZA_VIEW_ALL; v++) {
        if (strcmp(s, giza_view_to_str((giza_view_t)v)) == 0) {
            *out = (giza_view_t)v;
            return true;
        }
    }
    return false;
}

const char *giza_issue_kind_to_str(giza_issue_kind_t kind) {
    switch (kind) {
    case GIZA_ISSUE_STRAY_TMP:        return "stray temp file";
    case GIZA_ISSUE_READ_ONLY_FORMAT: return "read-only newer format";
    case GIZA_ISSUE_WARNING:          return "loader warning";
    case GIZA_ISSUE_CYCLE:            return "dependency cycle";
    case GIZA_ISSUE_BROKEN_BLOCKER:   return "broken blocked_by link";
    case GIZA_ISSUE_BROKEN_PROJECT:   return "broken project link";
    case GIZA_ISSUE_BROKEN_MILESTONE: return "broken milestone link";
    case GIZA_ISSUE_ARCHIVED_OPEN:    return "open archived task";
    default:                          return "issue";
    }
}

const char *giza_wait_reasons_to_str(unsigned reasons) {
    static char buf[96];
    size_t pos = 0;

    buf[0] = '\0';
    if (reasons == 0) {
        return buf;
    }
    struct { unsigned bit; const char *name; } parts[] = {
        { GIZA_WAIT_STATE,       "state" },
        { GIZA_WAIT_DATE,        "date" },
        { GIZA_WAIT_BLOCKED,     "blocked" },
        { GIZA_WAIT_BROKEN_LINK, "broken" }
    };
    for (size_t i = 0; i < sizeof parts / sizeof parts[0]; i++) {
        if ((reasons & parts[i].bit) == 0) {
            continue;
        }
        if (pos > 0 && pos + 1 < sizeof buf) {
            buf[pos++] = ',';
        }
        size_t n = strlen(parts[i].name);
        if (pos + n >= sizeof buf) {
            break;
        }
        memcpy(buf + pos, parts[i].name, n);
        pos += n;
    }
    buf[pos] = '\0';
    return buf;
}

static bool parse_ymd(const char *s, tam_date_t *out) {
    if (s == NULL || !giza_valid_date(s) || out == NULL) {
        return false;
    }
    out->year = (s[0] - '0') * 1000 + (s[1] - '0') * 100 +
                (s[2] - '0') * 10 + (s[3] - '0');
    out->month = (s[5] - '0') * 10 + (s[6] - '0');
    out->day = (s[8] - '0') * 10 + (s[9] - '0');
    return tam_date_valid(*out);
}

/* ISO YYYY-MM-DD strings compare chronologically as bytes. NULL sorts last. */
static int cmp_date_str(const char *a, const char *b) {
    if (a == NULL || a[0] == '\0') {
        return (b == NULL || b[0] == '\0') ? 0 : 1;
    }
    if (b == NULL || b[0] == '\0') {
        return -1;
    }
    return strcmp(a, b);
}

static int cmp_id(const char *a, const char *b) {
    return strcmp(a ? a : "", b ? b : "");
}

static int ascii_tolower(int c) {
    return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
}

static bool ascii_contains_ci(const char *hay, const char *needle) {
    if (needle == NULL || needle[0] == '\0') {
        return true;
    }
    if (hay == NULL) {
        return false;
    }
    size_t nlen = strlen(needle);
    for (const char *p = hay; *p != '\0'; p++) {
        size_t i = 0;
        while (i < nlen && p[i] != '\0' &&
               ascii_tolower((unsigned char)p[i]) ==
                   ascii_tolower((unsigned char)needle[i])) {
            i++;
        }
        if (i == nlen) {
            return true;
        }
    }
    return false;
}

static bool ascii_eq_ci(const char *a, const char *b) {
    if (a == NULL || b == NULL) {
        return false;
    }
    while (*a != '\0' && *b != '\0') {
        if (ascii_tolower((unsigned char)*a) !=
            ascii_tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static void *grow_array(void *ptr, size_t len, size_t elem_size) {
    size_t cap = len == 0 ? 8 : len * 2;
    return tam_reallocarray(ptr, cap, elem_size);
}

bool giza_task_is_open(const giza_task_t *task) {
    return task != NULL && task->state != GIZA_TASK_DONE &&
           task->state != GIZA_TASK_CANCELLED;
}

giza_err_t giza_today_local(char buf[11]) {
    tam_instant_t now;
    tam_datetime_t local;

    if (buf == NULL) {
        return GIZA_ERR_INVALID;
    }
    if (tam_instant_now(&now) != 0 ||
        tam_instant_to_local(now, &local, NULL) != 0 ||
        local.year < 0 || local.year > 9999) {
        return GIZA_ERR_IO;
    }
    snprintf(buf, 11, "%04lld-%02d-%02d",
             (long long)local.year, local.month, local.day);
    return GIZA_OK;
}

giza_err_t giza_workspace_next_task_id(const giza_workspace_t *ws,
                                       const char *date_ymd, char buf[32]) {
    char prefix[16];
    unsigned max_seq = 0;

    if (ws == NULL || !giza_valid_date(date_ymd) || buf == NULL) {
        return GIZA_ERR_INVALID;
    }
    snprintf(prefix, sizeof prefix, "t-%c%c%c%c%c%c%c%c-",
             date_ymd[0], date_ymd[1], date_ymd[2], date_ymd[3],
             date_ymd[5], date_ymd[6], date_ymd[8], date_ymd[9]);
    size_t plen = strlen(prefix);

    for (size_t i = 0; i < ws->tasks_len; i++) {
        const char *id = ws->tasks[i].id;
        if (id == NULL || strncmp(id, prefix, plen) != 0) {
            continue;
        }
        const char *p = id + plen;
        if (strlen(p) != 4) {
            continue;
        }
        unsigned seq = 0;
        bool digits = true;
        for (size_t k = 0; k < 4; k++) {
            if (p[k] < '0' || p[k] > '9') {
                digits = false;
                break;
            }
            seq = seq * 10 + (unsigned)(p[k] - '0');
        }
        if (digits && seq > max_seq) {
            max_seq = seq;
        }
    }
    if (max_seq >= 9999u) {
        return GIZA_ERR_INVALID;
    }
    snprintf(buf, 32, "t-%c%c%c%c%c%c%c%c-%04u",
             date_ymd[0], date_ymd[1], date_ymd[2], date_ymd[3],
             date_ymd[5], date_ymd[6], date_ymd[8], date_ymd[9],
             max_seq + 1u);
    return GIZA_OK;
}

giza_err_t giza_workspace_next_milestone_id(const giza_workspace_t *ws,
                                            const char *date_ymd,
                                            char buf[32]) {
    char prefix[16];
    unsigned max_seq = 0;

    if (ws == NULL || !giza_valid_date(date_ymd) || buf == NULL) {
        return GIZA_ERR_INVALID;
    }
    snprintf(prefix, sizeof prefix, "m-%c%c%c%c%c%c%c%c-",
             date_ymd[0], date_ymd[1], date_ymd[2], date_ymd[3],
             date_ymd[5], date_ymd[6], date_ymd[8], date_ymd[9]);
    size_t plen = strlen(prefix);

    for (size_t i = 0; i < ws->milestones_len; i++) {
        const char *id = ws->milestones[i].id;
        if (id == NULL || strncmp(id, prefix, plen) != 0) {
            continue;
        }
        const char *p = id + plen;
        if (strlen(p) != 4) {
            continue;
        }
        unsigned seq = 0;
        bool digits = true;
        for (size_t k = 0; k < 4; k++) {
            if (p[k] < '0' || p[k] > '9') {
                digits = false;
                break;
            }
            seq = seq * 10 + (unsigned)(p[k] - '0');
        }
        if (digits && seq > max_seq) {
            max_seq = seq;
        }
    }
    if (max_seq >= 9999u) {
        return GIZA_ERR_INVALID;
    }
    snprintf(buf, 32, "m-%c%c%c%c%c%c%c%c-%04u",
             date_ymd[0], date_ymd[1], date_ymd[2], date_ymd[3],
             date_ymd[5], date_ymd[6], date_ymd[8], date_ymd[9],
             max_seq + 1u);
    return GIZA_OK;
}

const giza_project_t *giza_workspace_resolve_project_const(
    const giza_workspace_t *ws, const char *ref) {
    const giza_project_t *p;

    if (ws == NULL || ref == NULL || ref[0] == '\0') {
        return NULL;
    }
    p = giza_workspace_find_project_const(ws, ref);
    if (p != NULL) {
        return p;
    }
    return giza_workspace_find_project_by_slug((giza_workspace_t *)ws, ref);
}

void giza_wait_info_free(giza_wait_info_t *info) {
    if (info == NULL) {
        return;
    }
    giza_str_list_free(&info->open_blockers);
    giza_str_list_free(&info->missing_blockers);
    info->reasons = 0;
}

giza_err_t giza_task_eval_wait(const giza_workspace_t *ws,
                               const giza_task_t *task, const char *today,
                               giza_wait_info_t *out) {
    giza_wait_info_t info;
    giza_err_t err;

    if (ws == NULL || task == NULL || !giza_valid_date(today) || out == NULL) {
        return GIZA_ERR_INVALID;
    }
    if (!giza_task_is_open(task)) {
        memset(out, 0, sizeof *out);
        return GIZA_OK;
    }
    memset(&info, 0, sizeof info);

    if (task->state == GIZA_TASK_WAITING) {
        info.reasons |= GIZA_WAIT_STATE;
    }
    if (task->wait_until != NULL && task->wait_until[0] != '\0' &&
        cmp_date_str(task->wait_until, today) > 0) {
        info.reasons |= GIZA_WAIT_DATE;
    }
    for (size_t i = 0; i < task->blocked_by.len; i++) {
        const char *blocker_id = task->blocked_by.items[i];
        const giza_task_t *pred = giza_workspace_find_task_const(ws, blocker_id);
        if (pred == NULL) {
            info.reasons |= GIZA_WAIT_BROKEN_LINK;
            err = giza_str_list_push(&info.missing_blockers, blocker_id,
                                     strlen(blocker_id));
        } else if (giza_task_is_open(pred)) {
            info.reasons |= GIZA_WAIT_BLOCKED;
            err = giza_str_list_push(&info.open_blockers, blocker_id,
                                     strlen(blocker_id));
        } else {
            continue;
        }
        if (err != GIZA_OK) {
            giza_wait_info_free(&info);
            return err;
        }
    }
    *out = info;
    return GIZA_OK;
}

giza_err_t giza_query_eval_task(const giza_workspace_t *ws,
                                const giza_task_t *task, const char *today,
                                int stale_days, giza_task_row_t *out) {
    giza_task_row_t row;
    tam_date_t today_date, updated_date;
    tam_instant_t inst;
    tam_datetime_t utc;
    int64_t diff = 0;
    int sd;

    if (ws == NULL || task == NULL || !giza_valid_date(today) || out == NULL) {
        return GIZA_ERR_INVALID;
    }
    memset(&row, 0, sizeof row);
    row.task = task;
    row.project = task->project_id != NULL
        ? giza_workspace_resolve_project_const(ws, task->project_id)
        : NULL;
    row.age_days = -1;

    if (parse_ymd(today, &today_date) &&
        task->updated_at != NULL &&
        tam_rfc3339_parse(task->updated_at, strlen(task->updated_at),
                          NULL, &inst) == 0 &&
        tam_instant_to_utc(inst, &utc) == 0) {
        updated_date.year = utc.year;
        updated_date.month = utc.month;
        updated_date.day = utc.day;
        if (tam_date_valid(updated_date) &&
            tam_date_diff_days(today_date, updated_date, &diff) == 0) {
            row.age_days = diff > 0 ? diff : 0;
        }
    }

    if (giza_task_is_open(task)) {
        if (task->due != NULL && task->due[0] != '\0') {
            row.overdue = cmp_date_str(task->due, today) < 0;
            row.due_today = cmp_date_str(task->due, today) == 0;
        }
        sd = stale_days < 0 ? ws->stale_days : stale_days;
        row.stale = sd > 0 && row.age_days >= 0 && row.age_days > sd;
    }
    row.wait.reasons = GIZA_WAIT_NONE;

    if (giza_task_eval_wait(ws, task, today, &row.wait) != GIZA_OK) {
        return GIZA_ERR_NOMEM;
    }
    *out = row;
    return GIZA_OK;
}

void giza_task_row_free(giza_task_row_t *row) {
    if (row != NULL) {
        giza_wait_info_free(&row->wait);
    }
}

giza_err_t giza_find_unblocked_by(const giza_workspace_t *ws,
                                  const char *completed_id, const char *today,
                                  giza_str_list_t *out_ids) {
    if (ws == NULL || completed_id == NULL || !giza_valid_date(today) ||
        out_ids == NULL) {
        return GIZA_ERR_INVALID;
    }
    for (size_t i = 0; i < ws->tasks_len; i++) {
        const giza_task_t *task = &ws->tasks[i];
        bool lists_completed = false;
        bool still_blocked = false;
        giza_err_t err;

        if (!giza_task_is_open(task) ||
            !giza_str_list_contains(&task->blocked_by, completed_id)) {
            continue;
        }
        if (task->state == GIZA_TASK_WAITING ||
            (task->wait_until != NULL && task->wait_until[0] != '\0' &&
             cmp_date_str(task->wait_until, today) > 0)) {
            continue;
        }
        for (size_t j = 0; j < task->blocked_by.len; j++) {
            const char *bid = task->blocked_by.items[j];
            const giza_task_t *pred;
            if (strcmp(bid, completed_id) == 0) {
                lists_completed = true;
                continue;
            }
            pred = giza_workspace_find_task_const(ws, bid);
            if (pred == NULL || giza_task_is_open(pred)) {
                still_blocked = true;
                break;
            }
        }
        if (!lists_completed || still_blocked) {
            continue;
        }
        err = giza_str_list_push(out_ids, task->id, strlen(task->id));
        if (err != GIZA_OK) {
            return err;
        }
    }
    return GIZA_OK;
}

static bool matches_view(const giza_task_row_t *row, giza_view_t view,
                         const char *today) {
    const giza_task_t *t = row->task;
    bool open = giza_task_is_open(t);
    bool waiting = row->wait.reasons != 0;

    switch (view) {
    case GIZA_VIEW_INBOX:
        return open && t->state == GIZA_TASK_INBOX;
    case GIZA_VIEW_TODAY:
        return open && !waiting &&
               (t->state == GIZA_TASK_DOING ||
                (t->due != NULL && t->due[0] != '\0' &&
                 cmp_date_str(t->due, today) <= 0) ||
                (t->scheduled != NULL && t->scheduled[0] != '\0' &&
                 cmp_date_str(t->scheduled, today) <= 0));
    case GIZA_VIEW_NEXT:
        return open && !waiting &&
               (t->state == GIZA_TASK_NEXT || t->state == GIZA_TASK_DOING);
    case GIZA_VIEW_WAITING:
        return open && waiting;
    case GIZA_VIEW_STALE:
        return open && row->stale;
    case GIZA_VIEW_SEARCH:
    case GIZA_VIEW_ALL:
        return true;
    default:
        return false;
    }
}

static bool matches_filter(const giza_workspace_t *ws,
                           const giza_task_row_t *row, giza_view_t view,
                           const giza_query_filter_t *filter) {
    const giza_task_t *t = row->task;
    const giza_project_t *proj = row->project;

    if (filter == NULL) {
        return true;
    }
    if (filter->project_ref != NULL && filter->project_ref[0] != '\0') {
        const giza_project_t *want =
            giza_workspace_resolve_project_const(ws, filter->project_ref);
        if (want == NULL || t->project_id == NULL ||
            strcmp(t->project_id, want->id) != 0) {
            return false;
        }
    }
    if (filter->milestone_id != NULL && filter->milestone_id[0] != '\0') {
        if (t->milestone_id == NULL ||
            strcmp(t->milestone_id, filter->milestone_id) != 0) {
            return false;
        }
    }
    if (filter->tag != NULL && filter->tag[0] != '\0') {
        bool found = false;
        for (size_t i = 0; i < t->tags.len; i++) {
            if (ascii_eq_ci(t->tags.items[i], filter->tag)) {
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
    }
    if (filter->has_state && t->state != filter->state) {
        return false;
    }
    if (filter->search != NULL && filter->search[0] != '\0') {
        const char *q = filter->search;
        bool found = ascii_contains_ci(t->id, q) ||
                     ascii_contains_ci(t->title, q) ||
                     ascii_contains_ci(t->waiting_on, q) ||
                     ascii_contains_ci(t->resume_note, q) ||
                     ascii_contains_ci(t->body, q) ||
                     ascii_contains_ci(t->assignee, q) ||
                     ascii_contains_ci(t->milestone_id, q);
        if (!found && t->milestone_id != NULL) {
            const giza_milestone_t *ms =
                giza_workspace_find_milestone_const(ws, t->milestone_id);
            if (ms != NULL) {
                found = ascii_contains_ci(ms->name, q) ||
                        ascii_contains_ci(ms->condition, q);
            }
        }
        if (!found && proj != NULL) {
            found = ascii_contains_ci(proj->id, q) ||
                    ascii_contains_ci(proj->slug, q) ||
                    ascii_contains_ci(proj->name, q);
        }
        if (!found) {
            for (size_t i = 0; i < t->tags.len; i++) {
                if (ascii_contains_ci(t->tags.items[i], q)) {
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            return false;
        }
    }
    if ((view == GIZA_VIEW_SEARCH || view == GIZA_VIEW_ALL) &&
        !filter->include_closed && !giza_task_is_open(t)) {
        return false;
    }
    return true;
}

typedef struct {
    giza_view_t view;
} sort_ctx_t;

static sort_ctx_t g_sort_ctx;
static int cmp_tasks_for_view(const giza_task_row_t *a,
                              const giza_task_row_t *b, giza_view_t view);

static int cmp_task_row_qsort(const void *pa, const void *pb) {
    return cmp_tasks_for_view((const giza_task_row_t *)pa,
                              (const giza_task_row_t *)pb, g_sort_ctx.view);
}

giza_err_t giza_query_tasks(const giza_workspace_t *ws, giza_view_t view,
                            const giza_query_filter_t *filter,
                            giza_query_result_t *out) {
    giza_query_filter_t fallback;
    giza_query_result_t res;
    const char *today;
    int stale_days;
    giza_err_t err = GIZA_OK;

    if (ws == NULL || out == NULL) {
        return GIZA_ERR_INVALID;
    }
    if (filter == NULL) {
        memset(&fallback, 0, sizeof fallback);
        fallback.stale_days = -1;
        filter = &fallback;
    }
    today = filter->today;
    if (!giza_valid_date(today) || view < GIZA_VIEW_INBOX ||
        view > GIZA_VIEW_ALL) {
        return GIZA_ERR_INVALID;
    }
    stale_days = filter->stale_days < 0 ? ws->stale_days : filter->stale_days;

    memset(&res, 0, sizeof res);
    for (size_t i = 0; i < ws->tasks_len; i++) {
        giza_task_row_t row;
        if (giza_query_eval_task(ws, &ws->tasks[i], today, stale_days, &row)
                != GIZA_OK) {
            err = GIZA_ERR_NOMEM;
            goto fail;
        }
        if (!matches_view(&row, view, today) ||
            !matches_filter(ws, &row, view, filter)) {
            giza_task_row_free(&row);
            continue;
        }
        if (res.len == res.cap) {
            void *grown = grow_array(res.items, res.len, sizeof *res.items);
            if (grown == NULL) {
                giza_task_row_free(&row);
                err = GIZA_ERR_NOMEM;
                goto fail;
            }
            res.items = grown;
            res.cap = res.cap == 0 ? 8 : res.cap * 2;
        }
        res.items[res.len++] = row;
    }
    if (res.len > 1) {
        g_sort_ctx.view = view;
        qsort(res.items, res.len, sizeof *res.items, cmp_task_row_qsort);
    }
    *out = res;
    return GIZA_OK;

fail:
    giza_query_result_free(&res);
    return err;
}

static int cmp_tasks_for_view(const giza_task_row_t *a,
                              const giza_task_row_t *b, giza_view_t view) {
    const giza_task_t *ta = a->task;
    const giza_task_t *tb = b->task;
    int c;

    switch (view) {
    case GIZA_VIEW_TODAY:
        c = (tb->state == GIZA_TASK_DOING) - (ta->state == GIZA_TASK_DOING);
        if (c != 0) return c;
        c = cmp_date_str(ta->due, tb->due);
        if (c != 0) return c;
        c = cmp_date_str(ta->scheduled, tb->scheduled);
        if (c != 0) return c;
        c = (int)tb->priority - (int)ta->priority;
        if (c != 0) return c;
        return cmp_id(ta->id, tb->id);
    case GIZA_VIEW_NEXT:
        c = (tb->state == GIZA_TASK_DOING) - (ta->state == GIZA_TASK_DOING);
        if (c != 0) return c;
        c = (int)tb->priority - (int)ta->priority;
        if (c != 0) return c;
        c = cmp_date_str(ta->due, tb->due);
        if (c != 0) return c;
        return cmp_id(ta->id, tb->id);
    case GIZA_VIEW_WAITING:
        c = cmp_date_str(ta->wait_until, tb->wait_until);
        if (c != 0) return c;
        return cmp_id(ta->id, tb->id);
    case GIZA_VIEW_INBOX:
        c = cmp_date_str(ta->created_at, tb->created_at);
        if (c != 0) return c;
        return cmp_id(ta->id, tb->id);
    case GIZA_VIEW_STALE:
        if (a->age_days != b->age_days) {
            return a->age_days > b->age_days ? -1 : 1;
        }
        return cmp_id(ta->id, tb->id);
    case GIZA_VIEW_SEARCH:
    case GIZA_VIEW_ALL:
    default:
        return cmp_id(ta->id, tb->id);
    }
}

static int cmp_project_status(giza_project_status_t s) {
    switch (s) {
    case GIZA_PROJECT_ACTIVE:  return 0;
    case GIZA_PROJECT_PAUSED:  return 1;
    case GIZA_PROJECT_DONE:    return 2;
    case GIZA_PROJECT_ARCHIVED:return 3;
    default:                   return 4;
    }
}

static int cmp_project_row(const void *pa, const void *pb) {
    const giza_project_row_t *a = pa;
    const giza_project_row_t *b = pb;
    int c = cmp_project_status(a->project->status) -
            cmp_project_status(b->project->status);
    if (c != 0) {
        return c;
    }
    return strcmp(a->project->slug ? a->project->slug : "",
                  b->project->slug ? b->project->slug : "");
}

giza_wip_status_t giza_query_wip(const giza_workspace_t *ws) {
    giza_wip_status_t wip = { 0, 0, false };
    if (ws == NULL) {
        return wip;
    }
    for (size_t i = 0; i < ws->tasks_len; i++) {
        if (ws->tasks[i].state == GIZA_TASK_DOING) {
            wip.count++;
        }
    }
    wip.limit = ws->default_wip_limit;
    wip.exceeded = wip.limit > 0 && wip.count > (size_t)wip.limit;
    return wip;
}

giza_err_t giza_query_projects(const giza_workspace_t *ws, const char *today,
                               int stale_days, giza_project_list_t *out) {
    giza_project_list_t list;
    int sd;

    if (ws == NULL || !giza_valid_date(today) || out == NULL) {
        return GIZA_ERR_INVALID;
    }
    memset(&list, 0, sizeof list);
    sd = stale_days < 0 ? ws->stale_days : stale_days;

    for (size_t p = 0; p < ws->projects_len; p++) {
        const giza_project_t *proj = &ws->projects[p];
        giza_project_row_t row;

        memset(&row, 0, sizeof row);
        row.project = proj;
        row.wip.limit = proj->wip_limit < 0
            ? ws->default_wip_limit : proj->wip_limit;
        for (size_t t = 0; t < ws->tasks_len; t++) {
            const giza_task_t *task = &ws->tasks[t];
            giza_task_row_t eval;
            if (task->project_id == NULL ||
                strcmp(task->project_id, proj->id) != 0) {
                continue;
            }
            if (giza_query_eval_task(ws, task, today, sd, &eval) != GIZA_OK) {
                giza_project_list_free(&list);
                return GIZA_ERR_NOMEM;
            }
            if (giza_task_is_open(task)) {
                row.open_count++;
            }
            switch (task->state) {
            case GIZA_TASK_DOING:   row.doing_count++; break;
            case GIZA_TASK_NEXT:    row.next_count++; break;
            case GIZA_TASK_WAITING: row.waiting_count++; break;
            case GIZA_TASK_DONE:
            case GIZA_TASK_CANCELLED: row.done_count++; break;
            default: break;
            }
            if (eval.stale) {
                row.stale_count++;
            }
            giza_task_row_free(&eval);
        }
        row.wip.count = row.doing_count;
        row.wip.exceeded = row.wip.limit > 0 &&
                           row.wip.count > (size_t)row.wip.limit;
        if (list.len == list.cap) {
            void *grown = grow_array(list.items, list.len,
                                     sizeof *list.items);
            if (grown == NULL) {
                giza_project_list_free(&list);
                return GIZA_ERR_NOMEM;
            }
            list.items = grown;
            list.cap = list.cap == 0 ? 8 : list.cap * 2;
        }
        list.items[list.len++] = row;
    }
    if (list.len > 1) {
        qsort(list.items, list.len, sizeof *list.items, cmp_project_row);
    }
    *out = list;
    return GIZA_OK;
}

void giza_project_list_free(giza_project_list_t *list) {
    if (list == NULL) {
        return;
    }
    free(list->items);
    memset(list, 0, sizeof *list);
}

void giza_query_result_free(giza_query_result_t *res) {
    if (res == NULL) {
        return;
    }
    for (size_t i = 0; i < res->len; i++) {
        giza_task_row_free(&res->items[i]);
    }
    free(res->items);
    memset(res, 0, sizeof *res);
}

static giza_err_t add_issue(giza_check_report_t *report,
                            giza_issue_kind_t kind, const char *subject,
                            const char *detail) {
    if (report->issues_len == report->issues_cap) {
        void *grown = grow_array(report->issues, report->issues_len,
                                 sizeof *report->issues);
        if (grown == NULL) {
            return GIZA_ERR_NOMEM;
        }
        report->issues = grown;
        report->issues_cap = report->issues_cap == 0 ? 8 : report->issues_cap * 2;
    }
    giza_check_issue_t *issue = &report->issues[report->issues_len];
    memset(issue, 0, sizeof *issue);
    issue->kind = kind;
    issue->subject = strdup(subject ? subject : "");
    issue->detail = strdup(detail ? detail : "");
    if (issue->subject == NULL || issue->detail == NULL) {
        free(issue->subject);
        free(issue->detail);
        return GIZA_ERR_NOMEM;
    }
    report->issues_len++;
    return GIZA_OK;
}

void giza_check_report_free(giza_check_report_t *report) {
    if (report == NULL) {
        return;
    }
    for (size_t i = 0; i < report->issues_len; i++) {
        free(report->issues[i].subject);
        free(report->issues[i].detail);
    }
    free(report->issues);
    giza_project_list_free(&report->projects);
    memset(report, 0, sizeof *report);
}

giza_err_t giza_workspace_check(const giza_workspace_t *ws, const char *today,
                                giza_check_report_t *out) {
    giza_check_report_t report;
    char detail[256];
    const char *cycle_id = NULL;
    giza_err_t err;

    if (ws == NULL || !giza_valid_date(today) || out == NULL) {
        return GIZA_ERR_INVALID;
    }
    memset(&report, 0, sizeof report);
    report.overall_wip = giza_query_wip(ws);
    err = giza_query_projects(ws, today, -1, &report.projects);
    if (err != GIZA_OK) {
        goto fail;
    }

    for (size_t i = 0; i < ws->stray_tmps.len; i++) {
        snprintf(detail, sizeof detail,
                 "stray temporary file left by an interrupted save");
        err = add_issue(&report, GIZA_ISSUE_STRAY_TMP,
                        ws->stray_tmps.items[i], detail);
        if (err != GIZA_OK) goto fail;
    }
    for (size_t i = 0; i < ws->warnings.len; i++) {
        err = add_issue(&report, GIZA_ISSUE_WARNING, "giza.conf",
                        ws->warnings.items[i]);
        if (err != GIZA_OK) goto fail;
    }
    if (ws->config_read_only) {
        snprintf(detail, sizeof detail, "giza.conf uses format %d",
                 ws->format_version);
        err = add_issue(&report, GIZA_ISSUE_READ_ONLY_FORMAT, "giza.conf", detail);
        if (err != GIZA_OK) goto fail;
    }
    for (size_t i = 0; i < ws->projects_len; i++) {
        const giza_project_t *p = &ws->projects[i];
        if (p->read_only || p->format_version > GIZA_FORMAT_VERSION) {
            snprintf(detail, sizeof detail,
                     "project uses format %d (supported: %d)",
                     p->format_version, GIZA_FORMAT_VERSION);
            err = add_issue(&report, GIZA_ISSUE_READ_ONLY_FORMAT, p->id, detail);
            if (err != GIZA_OK) goto fail;
        }
    }
    for (size_t i = 0; i < ws->milestones_len; i++) {
        const giza_milestone_t *ms = &ws->milestones[i];
        if (ms->read_only || ms->format_version > GIZA_FORMAT_VERSION) {
            snprintf(detail, sizeof detail,
                     "milestone uses format %d (supported: %d)",
                     ms->format_version, GIZA_FORMAT_VERSION);
            err = add_issue(&report, GIZA_ISSUE_READ_ONLY_FORMAT, ms->id, detail);
            if (err != GIZA_OK) goto fail;
        }
        if (ms->project_id != NULL && ms->project_id[0] != '\0' &&
            giza_workspace_find_project_const(ws, ms->project_id) == NULL) {
            snprintf(detail, sizeof detail, "project '%s' not found",
                     ms->project_id);
            err = add_issue(&report, GIZA_ISSUE_BROKEN_PROJECT, ms->id, detail);
            if (err != GIZA_OK) goto fail;
        }
    }
    for (size_t i = 0; i < ws->tasks_len; i++) {
        const giza_task_t *t = &ws->tasks[i];
        if (t->read_only || t->format_version > GIZA_FORMAT_VERSION) {
            snprintf(detail, sizeof detail,
                     "task uses format %d (supported: %d)",
                     t->format_version, GIZA_FORMAT_VERSION);
            err = add_issue(&report, GIZA_ISSUE_READ_ONLY_FORMAT, t->id, detail);
            if (err != GIZA_OK) goto fail;
        }
        if (t->archived && giza_task_is_open(t)) {
            snprintf(detail, sizeof detail,
                     "archived task is still in state %s",
                     giza_task_state_to_str(t->state));
            err = add_issue(&report, GIZA_ISSUE_ARCHIVED_OPEN, t->id, detail);
            if (err != GIZA_OK) goto fail;
        }
        if (t->project_id != NULL && t->project_id[0] != '\0' &&
            giza_workspace_find_project_const(ws, t->project_id) == NULL) {
            snprintf(detail, sizeof detail, "project '%s' not found",
                     t->project_id);
            err = add_issue(&report, GIZA_ISSUE_BROKEN_PROJECT, t->id, detail);
            if (err != GIZA_OK) goto fail;
        }
        if (t->milestone_id != NULL && t->milestone_id[0] != '\0' &&
            giza_workspace_find_milestone_const(ws, t->milestone_id) == NULL) {
            snprintf(detail, sizeof detail, "milestone '%s' not found",
                     t->milestone_id);
            err = add_issue(&report, GIZA_ISSUE_BROKEN_MILESTONE, t->id, detail);
            if (err != GIZA_OK) goto fail;
        }
        for (size_t j = 0; j < t->blocked_by.len; j++) {
            const char *bid = t->blocked_by.items[j];
            if (giza_workspace_find_task_const(ws, bid) == NULL) {
                snprintf(detail, sizeof detail,
                         "blocked_by '%s' not found in workspace", bid);
                err = add_issue(&report, GIZA_ISSUE_BROKEN_BLOCKER, t->id, detail);
                if (err != GIZA_OK) goto fail;
            }
        }
    }
    if (giza_workspace_detect_cycles(ws, &cycle_id)) {
        snprintf(detail, sizeof detail, "blocked_by cycle through task %s",
                 cycle_id ? cycle_id : "(unknown)");
        err = add_issue(&report, GIZA_ISSUE_CYCLE,
                        cycle_id ? cycle_id : "workspace", detail);
        if (err != GIZA_OK) goto fail;
    }
    *out = report;
    return GIZA_OK;

fail:
    giza_check_report_free(&report);
    return err;
}

/* ------------------------- recurrence (0.3.0) ------------------------- */

static bool format_ymd(tam_date_t d, char buf[11]) {
    if (!tam_date_valid(d) || d.year < 0 || d.year > 9999) {
        return false;
    }
    snprintf(buf, 11, "%04lld-%02d-%02d",
             (long long)d.year, d.month, d.day);
    return true;
}

/* anchor + k whole intervals; month arithmetic re-clamps from the
 * anchor's day each call, so Jan 31 + 2mo is Mar 31, not Mar 28. */
static bool add_interval(tam_date_t anchor, const giza_repeat_t *repeat,
                         int64_t k, tam_date_t *out) {
    if (repeat->unit == 'm') {
        return tam_date_add_months(anchor, (int64_t)repeat->count * k,
                                   out) == 0;
    }
    int64_t step = (int64_t)repeat->count * (repeat->unit == 'w' ? 7 : 1);
    return tam_date_add_days(anchor, step * k, out) == 0;
}

giza_err_t giza_task_refresh_repeat_anchor(giza_task_t *task) {
    const char *anchor;

    if (task == NULL) {
        return GIZA_ERR_INVALID;
    }
    if (task->repeat.mode == GIZA_REPEAT_NONE) {
        free(task->repeat_anchor);
        task->repeat_anchor = NULL;
        return GIZA_OK;
    }
    anchor = task->scheduled != NULL && task->scheduled[0] != '\0'
                 ? task->scheduled
                 : task->due;
    if (anchor == NULL || anchor[0] == '\0') {
        free(task->repeat_anchor);
        task->repeat_anchor = NULL;
        return GIZA_OK;
    }
    if (!giza_valid_date(anchor)) {
        return GIZA_ERR_INVALID;
    }
    return giza_set_str(&task->repeat_anchor, anchor);
}

/* The successor already spawned for parent, or NULL. A linked
 * successor (repeat_of) always wins; otherwise a legacy 0.3.0
 * successor is recognized by the title, rule, milestone, and dates
 * computed from parent, so pre-link workspaces heal without
 * duplicating. *linked reports which kind matched. */
static giza_task_t *find_successor(giza_workspace_t *ws,
                                   const giza_task_t *parent,
                                   const char *next_scheduled,
                                   const char *next_due, bool *linked) {
    for (size_t i = 0; i < ws->tasks_len; i++) {
        giza_task_t *t = &ws->tasks[i];

        if (t->id == NULL || parent->id == NULL ||
            strcmp(t->id, parent->id) == 0) {
            continue;
        }
        if (t->repeat_of != NULL &&
            strcmp(t->repeat_of, parent->id) == 0) {
            *linked = true;
            return t;
        }
    }
    for (size_t i = 0; i < ws->tasks_len; i++) {
        giza_task_t *t = &ws->tasks[i];
        const char *ts = t->scheduled != NULL ? t->scheduled : "";
        const char *td = t->due != NULL ? t->due : "";
        const char *ps = next_scheduled != NULL ? next_scheduled : "";
        const char *pd = next_due != NULL ? next_due : "";

        if (t->id == NULL || parent->id == NULL ||
            strcmp(t->id, parent->id) == 0 || t->repeat_of != NULL ||
            t->repeat.mode != parent->repeat.mode ||
            t->repeat.count != parent->repeat.count ||
            t->repeat.unit != parent->repeat.unit ||
            t->title == NULL || parent->title == NULL ||
            strcmp(t->title, parent->title) != 0 ||
            strcmp(t->milestone_id != NULL ? t->milestone_id : "",
                   parent->milestone_id != NULL
                       ? parent->milestone_id
                       : "") != 0 ||
            strcmp(ts, ps) != 0 || strcmp(td, pd) != 0) {
            continue;
        }
        *linked = false;
        return t;
    }
    return NULL;
}

giza_err_t giza_repeat_next(const giza_task_t *task,
                            const char *completed_date,
                            char scheduled_out[11], char due_out[11]) {
    tam_date_t completed, anchor, cadence, next;
    const char *anchor_str;
    const char *cadence_str;
    bool has_scheduled;

    if (task == NULL || scheduled_out == NULL || due_out == NULL ||
        !giza_valid_date(completed_date) ||
        task->repeat.mode == GIZA_REPEAT_NONE || task->repeat.count < 1 ||
        (task->repeat.unit != 'd' && task->repeat.unit != 'w' &&
         task->repeat.unit != 'm')) {
        return GIZA_ERR_INVALID;
    }
    scheduled_out[0] = '\0';
    due_out[0] = '\0';
    has_scheduled = task->scheduled != NULL && task->scheduled[0] != '\0';
    anchor_str = has_scheduled ? task->scheduled : task->due;
    if (anchor_str == NULL || anchor_str[0] == '\0' ||
        !parse_ymd(anchor_str, &anchor) || !parse_ymd(completed_date, &completed)) {
        return GIZA_ERR_INVALID;
    }
    /* Fixed cadence runs from the persisted anchor when present, so a
     * clamped successor (Feb 28 for a Jan 31 series) does not drift. */
    cadence_str = task->repeat_anchor != NULL &&
                          task->repeat_anchor[0] != '\0'
                      ? task->repeat_anchor
                      : anchor_str;
    if (!parse_ymd(cadence_str, &cadence)) {
        return GIZA_ERR_INVALID;
    }

    if (task->repeat.mode == GIZA_REPEAT_AFTER_DONE) {
        if (!add_interval(completed, &task->repeat, 1, &next)) {
            return GIZA_ERR_INVALID;
        }
    } else {
        int64_t k;
        bool found = false;

        for (k = 0; k <= 200000; k++) {
            if (!add_interval(cadence, &task->repeat, k, &next)) {
                return GIZA_ERR_INVALID;
            }
            if (tam_date_cmp(next, completed) > 0) {
                found = true;
                break;
            }
        }
        if (!found) {
            return GIZA_ERR_INVALID;
        }
    }

    if (has_scheduled) {
        if (!format_ymd(next, scheduled_out)) {
            return GIZA_ERR_INVALID;
        }
        if (task->due != NULL && task->due[0] != '\0') {
            tam_date_t due, shifted;
            int64_t offset;

            if (!parse_ymd(task->due, &due) ||
                tam_date_diff_days(due, anchor, &offset) != 0 ||
                tam_date_add_days(next, offset, &shifted) != 0 ||
                !format_ymd(shifted, due_out)) {
                scheduled_out[0] = '\0';
                return GIZA_ERR_INVALID;
            }
        }
    } else if (!format_ymd(next, due_out)) {
        return GIZA_ERR_INVALID;
    }
    return GIZA_OK;
}

giza_err_t giza_task_complete_with_recurrence(giza_workspace_t *ws,
                                              giza_task_t *task,
                                              const char *now_utc,
                                              const char *today,
                                              char successor_id[32]) {
    char next_scheduled[11] = "";
    char next_due[11] = "";
    bool was_open, recur, heal;
    giza_task_t succ;
    char idbuf[32];
    giza_err_t err;

    if (ws == NULL || task == NULL || !giza_valid_timestamp(now_utc) ||
        !giza_valid_date(today)) {
        return GIZA_ERR_INVALID;
    }
    if (successor_id != NULL) {
        successor_id[0] = '\0';
    }
    was_open = giza_task_is_open(task);
    recur = was_open && task->repeat.mode != GIZA_REPEAT_NONE;
    /* Already done with a rule but no successor on disk: the B2 state
     * left by a failed successor save. Retrying heals it. */
    heal = !was_open && task->state == GIZA_TASK_DONE &&
           task->repeat.mode != GIZA_REPEAT_NONE;
    if (recur || heal) {
        bool linked = false;
        giza_task_t *existing;

        /* Heal dating uses the retry's logical today, like a normal
         * completion: fixed cadence stays on the anchor cadence, and
         * after-done counts from the successful retry. (completed_at
         * is wall-clock UTC and diverges from the logical today.) */
        err = giza_repeat_next(task, today, next_scheduled, next_due);
        if (err != GIZA_OK) {
            return err;
        }
        existing = find_successor(ws, task, next_scheduled, next_due,
                                  &linked);
        if (existing != NULL) {
            char existing_id[32];

            snprintf(existing_id, sizeof existing_id, "%s",
                     existing->id != NULL ? existing->id : "");
            if (!linked) {
                err = giza_set_str(&existing->repeat_of, task->id);
                if (err != GIZA_OK) {
                    return err;
                }
                existing->dirty = true;
            }
            if (was_open) {
                err = giza_task_set_state(task, GIZA_TASK_DONE, now_utc);
                if (err != GIZA_OK) {
                    return err;
                }
                if (successor_id != NULL) {
                    snprintf(successor_id, 32, "%s", existing_id);
                }
            } else if (existing->dirty && successor_id != NULL) {
                /* Unsaved successor: a legacy backfill just now, or a
                 * linked successor whose save failed earlier in this
                 * session. Report it so the caller saves it; a saved
                 * successor stays silent on a plain retry. */
                snprintf(successor_id, 32, "%s", existing_id);
            }
            return GIZA_OK;
        }
    }
    if (!heal) {
        err = giza_task_set_state(task, GIZA_TASK_DONE, now_utc);
        if (err != GIZA_OK || !recur) {
            return err;
        }
    }

    err = giza_workspace_next_task_id(ws, today, idbuf);
    if (err != GIZA_OK) {
        return err;
    }
    giza_task_init(&succ);
    succ.state = GIZA_TASK_NEXT;
    succ.priority = task->priority;
    succ.repeat = task->repeat;
    succ.visibility = task->visibility;
    succ.billable = task->billable;
    succ.dirty = true;
    err = giza_set_str(&succ.id, idbuf);
    if (err == GIZA_OK) err = giza_set_str(&succ.title, task->title);
    if (err == GIZA_OK) err = giza_set_str(&succ.project_id, task->project_id);
    if (err == GIZA_OK) err = giza_set_str(&succ.milestone_id, task->milestone_id);
    if (err == GIZA_OK) err = giza_set_str(&succ.assignee, task->assignee);
    if (err == GIZA_OK) {
        const char *anchor =
            task->repeat_anchor != NULL && task->repeat_anchor[0] != '\0'
                ? task->repeat_anchor
                : (task->scheduled != NULL && task->scheduled[0] != '\0'
                       ? task->scheduled
                       : task->due);
        err = giza_set_str(&succ.repeat_anchor, anchor);
    }
    if (err == GIZA_OK) err = giza_set_str(&succ.repeat_of, task->id);
    if (err == GIZA_OK && next_scheduled[0] != '\0') {
        err = giza_set_str(&succ.scheduled, next_scheduled);
    }
    if (err == GIZA_OK && next_due[0] != '\0') {
        err = giza_set_str(&succ.due, next_due);
    }
    if (err == GIZA_OK) err = giza_set_str(&succ.created_at, now_utc);
    if (err == GIZA_OK) err = giza_set_str(&succ.updated_at, now_utc);
    for (size_t i = 0; err == GIZA_OK && i < task->tags.len; i++) {
        err = giza_str_list_push(&succ.tags, task->tags.items[i],
                                 strlen(task->tags.items[i]));
    }
    if (err == GIZA_OK) {
        err = giza_workspace_add_task(ws, &succ, NULL);
    }
    if (err != GIZA_OK) {
        giza_task_free(&succ);
        return err;
    }
    if (successor_id != NULL) {
        snprintf(successor_id, 32, "%s", idbuf);
    }
    return GIZA_OK;
}

/* ------------------------- milestones (0.3.0) ------------------------- */

static int cmp_milestone_row(const void *pa, const void *pb) {
    const giza_milestone_row_t *a = pa;
    const giza_milestone_row_t *b = pb;
    int c = cmp_date_str(a->milestone->target_date,
                         b->milestone->target_date);

    if (c != 0) {
        return c;
    }
    return cmp_id(a->milestone->id, b->milestone->id);
}

giza_err_t giza_query_milestones(const giza_workspace_t *ws,
                                 const char *today,
                                 giza_milestone_list_t *out) {
    giza_milestone_list_t list;

    if (ws == NULL || !giza_valid_date(today) || out == NULL) {
        return GIZA_ERR_INVALID;
    }
    memset(&list, 0, sizeof list);

    for (size_t m = 0; m < ws->milestones_len; m++) {
        const giza_milestone_t *ms = &ws->milestones[m];
        giza_milestone_row_t row;
        tam_date_t baseline, target;

        memset(&row, 0, sizeof row);
        row.milestone = ms;
        row.project = ms->project_id != NULL
            ? giza_workspace_find_project_const(ws, ms->project_id) : NULL;
        if (ms->baseline_date != NULL && ms->target_date != NULL &&
            parse_ymd(ms->baseline_date, &baseline) &&
            parse_ymd(ms->target_date, &target) &&
            tam_date_diff_days(target, baseline, &row.slip_days) == 0) {
            row.has_slip = true;
        }
        row.overdue = ms->status == GIZA_MILESTONE_OPEN &&
                      ms->target_date != NULL && ms->target_date[0] != '\0' &&
                      cmp_date_str(ms->target_date, today) < 0;
        for (size_t t = 0; t < ws->tasks_len; t++) {
            const giza_task_t *task = &ws->tasks[t];
            bool growth = false;

            if (task->milestone_id == NULL || ms->id == NULL ||
                strcmp(task->milestone_id, ms->id) != 0) {
                continue;
            }
            row.total_count++;
            if (giza_task_is_open(task)) {
                row.open_count++;
            } else if (task->state == GIZA_TASK_DONE) {
                row.done_count++;
            } else {
                row.cancelled_count++;
            }
            if (ms->baseline_date != NULL && task->created_at != NULL &&
                strlen(task->created_at) >= 10) {
                char created[11];

                memcpy(created, task->created_at, 10);
                created[10] = '\0';
                if (giza_valid_date(created) &&
                    cmp_date_str(created, ms->baseline_date) > 0) {
                    growth = true;
                }
            }
            if (growth) {
                row.growth_count++;
            } else {
                row.baseline_count++;
            }
        }
        if (list.len == list.cap) {
            void *grown = grow_array(list.items, list.len, sizeof *list.items);
            if (grown == NULL) {
                giza_milestone_list_free(&list);
                return GIZA_ERR_NOMEM;
            }
            list.items = grown;
            list.cap = list.cap == 0 ? 8 : list.cap * 2;
        }
        list.items[list.len++] = row;
    }
    if (list.len > 1) {
        qsort(list.items, list.len, sizeof *list.items, cmp_milestone_row);
    }
    *out = list;
    return GIZA_OK;
}

void giza_milestone_list_free(giza_milestone_list_t *list) {
    if (list == NULL) {
        return;
    }
    free(list->items);
    memset(list, 0, sizeof *list);
}

/* --------------------------- time tracking -------------------------- */

giza_err_t giza_workspace_next_time_id(const giza_workspace_t *ws,
                                       const char *date_ymd, char buf[32]) {
    char prefix[16];
    unsigned max_seq = 0;

    if (ws == NULL || !giza_valid_date(date_ymd) || buf == NULL) {
        return GIZA_ERR_INVALID;
    }
    snprintf(prefix, sizeof prefix, "e-%c%c%c%c%c%c%c%c-",
             date_ymd[0], date_ymd[1], date_ymd[2], date_ymd[3],
             date_ymd[5], date_ymd[6], date_ymd[8], date_ymd[9]);
    size_t plen = strlen(prefix);

    for (size_t i = 0; i < ws->time_entries_len; i++) {
        const char *id = ws->time_entries[i].id;
        if (id == NULL || strncmp(id, prefix, plen) != 0) {
            continue;
        }
        const char *p = id + plen;
        if (strlen(p) != 4) {
            continue;
        }
        unsigned seq = 0;
        bool digits = true;
        for (size_t k = 0; k < 4; k++) {
            if (p[k] < '0' || p[k] > '9') {
                digits = false;
                break;
            }
            seq = seq * 10 + (unsigned)(p[k] - '0');
        }
        if (digits && seq > max_seq) {
            max_seq = seq;
        }
    }
    if (max_seq >= 9999u) {
        return GIZA_ERR_INVALID;
    }
    snprintf(buf, 32, "e-%c%c%c%c%c%c%c%c-%04u",
             date_ymd[0], date_ymd[1], date_ymd[2], date_ymd[3],
             date_ymd[5], date_ymd[6], date_ymd[8], date_ymd[9],
             max_seq + 1u);
    return GIZA_OK;
}

const giza_time_entry_t *giza_time_running_const(const giza_workspace_t *ws) {
    size_t i;

    if (ws == NULL) {
        return NULL;
    }
    for (i = 0; i < ws->time_entries_len; i++) {
        if (ws->time_entries[i].end == NULL ||
            ws->time_entries[i].end[0] == '\0') {
            return &ws->time_entries[i];
        }
    }
    return NULL;
}

giza_time_entry_t *giza_time_running(giza_workspace_t *ws) {
    return (giza_time_entry_t *)giza_time_running_const(ws);
}

static giza_err_t time_entry_create(giza_workspace_t *ws,
                                    const char *task_id,
                                    const char *project_id,
                                    const char *start, const char *end,
                                    bool billable, const char *note,
                                    giza_time_entry_t **out) {
    giza_time_entry_t te;
    char date_part[11];
    char idbuf[32];
    giza_err_t err;

    if (ws == NULL || !giza_valid_timestamp(start) ||
        (end != NULL && end[0] != '\0' && !giza_valid_timestamp(end))) {
        return GIZA_ERR_INVALID;
    }
    if (end != NULL && end[0] != '\0' && strcmp(end, start) < 0) {
        return GIZA_ERR_INVALID;
    }
    if (task_id != NULL && task_id[0] != '\0' &&
        giza_workspace_find_task_const(ws, task_id) == NULL) {
        return GIZA_ERR_NOT_FOUND;
    }
    if (project_id != NULL && project_id[0] != '\0' &&
        giza_workspace_find_project_const(ws, project_id) == NULL) {
        return GIZA_ERR_NOT_FOUND;
    }
    if ((end == NULL || end[0] == '\0') &&
        giza_time_running_const(ws) != NULL) {
        return GIZA_ERR_INVALID;
    }

    memcpy(date_part, start, 10);
    date_part[10] = '\0';
    err = giza_workspace_next_time_id(ws, date_part, idbuf);
    if (err != GIZA_OK) {
        return err;
    }

    giza_time_entry_init(&te);
    err = giza_set_str(&te.id, idbuf);
    if (err == GIZA_OK && task_id != NULL && task_id[0] != '\0') {
        err = giza_set_str(&te.task_id, task_id);
    }
    if (err == GIZA_OK && project_id != NULL && project_id[0] != '\0') {
        err = giza_set_str(&te.project_id, project_id);
    }
    if (err == GIZA_OK) err = giza_set_str(&te.start, start);
    if (err == GIZA_OK && end != NULL && end[0] != '\0') {
        err = giza_set_str(&te.end, end);
    }
    if (err == GIZA_OK && note != NULL && note[0] != '\0') {
        err = giza_set_str(&te.note, note);
    }
    te.billable = billable;
    if (err != GIZA_OK) {
        giza_time_entry_free(&te);
        return err;
    }
    err = giza_workspace_add_time_entry(ws, &te, out);
    if (err != GIZA_OK) {
        giza_time_entry_free(&te);
    }
    return err;
}

giza_err_t giza_time_start(giza_workspace_t *ws, const char *task_id,
                           const char *project_id, const char *now_utc,
                           bool billable, const char *note,
                           giza_time_entry_t **out) {
    return time_entry_create(ws, task_id, project_id, now_utc, NULL,
                             billable, note, out);
}

giza_err_t giza_time_add(giza_workspace_t *ws, const char *task_id,
                         const char *project_id, const char *start,
                         const char *end, bool billable, const char *note,
                         giza_time_entry_t **out) {
    return time_entry_create(ws, task_id, project_id, start, end,
                             billable, note, out);
}

giza_err_t giza_time_stop(giza_workspace_t *ws, const char *entry_id,
                          const char *now_utc, giza_time_entry_t **out) {
    giza_time_entry_t *te;
    char month[8];
    giza_err_t err;

    if (ws == NULL || !giza_valid_timestamp(now_utc)) {
        return GIZA_ERR_INVALID;
    }
    te = entry_id != NULL ? giza_workspace_find_time_entry(ws, entry_id)
                          : giza_time_running(ws);
    if (te == NULL) {
        return GIZA_ERR_NOT_FOUND;
    }
    if (te->end != NULL && te->end[0] != '\0') {
        return GIZA_ERR_INVALID;
    }
    if (strcmp(now_utc, te->start) < 0) {
        return GIZA_ERR_INVALID;
    }
    err = giza_set_str(&te->end, now_utc);
    if (err != GIZA_OK) {
        return err;
    }
    if (giza_time_month_of(te->start, month)) {
        err = giza_workspace_time_touch_month(ws, month);
        if (err != GIZA_OK) {
            return err;
        }
    }
    if (out != NULL) {
        *out = te;
    }
    return GIZA_OK;
}

static void set_or_clear(char **dst, const char *value) {
    if (value[0] == '\0') {
        free(*dst);
        *dst = NULL;
    }
}

giza_err_t giza_time_correct(giza_workspace_t *ws, const char *entry_id,
                             const giza_time_correction_t *corr) {
    giza_time_entry_t *te;
    const char *new_start;
    const char *new_end;
    char old_month[8] = "";
    char new_month[8] = "";
    giza_err_t err;

    if (ws == NULL || entry_id == NULL || corr == NULL) {
        return GIZA_ERR_INVALID;
    }
    te = giza_workspace_find_time_entry(ws, entry_id);
    if (te == NULL) {
        return GIZA_ERR_NOT_FOUND;
    }
    new_start = corr->start != NULL ? corr->start : te->start;
    new_end = corr->end != NULL ? corr->end : te->end;
    if (!giza_valid_timestamp(new_start) ||
        (new_end != NULL && new_end[0] != '\0' &&
         !giza_valid_timestamp(new_end)) ||
        (new_end != NULL && new_end[0] != '\0' &&
         strcmp(new_end, new_start) < 0) ||
        (corr->task_id != NULL && corr->task_id[0] != '\0' &&
         giza_workspace_find_task_const(ws, corr->task_id) == NULL) ||
        (corr->project_id != NULL && corr->project_id[0] != '\0' &&
         giza_workspace_find_project_const(ws, corr->project_id) == NULL) ||
        corr->billable < -1 || corr->billable > 1) {
        return GIZA_ERR_INVALID;
    }
    if (new_end == NULL || new_end[0] == '\0') {
        const giza_time_entry_t *running = giza_time_running_const(ws);

        if (running != NULL && running != te) {
            return GIZA_ERR_INVALID;
        }
    }
    (void)giza_time_month_of(te->start, old_month);

    if (corr->start != NULL) {
        err = giza_set_str(&te->start, corr->start);
        if (err != GIZA_OK) return err;
    }
    if (corr->end != NULL) {
        if (corr->end[0] == '\0') {
            free(te->end);
            te->end = NULL;
        } else {
            err = giza_set_str(&te->end, corr->end);
            if (err != GIZA_OK) return err;
        }
    }
    if (corr->task_id != NULL) {
        if (corr->task_id[0] == '\0') {
            set_or_clear(&te->task_id, corr->task_id);
        } else {
            err = giza_set_str(&te->task_id, corr->task_id);
            if (err != GIZA_OK) return err;
        }
    }
    if (corr->project_id != NULL) {
        if (corr->project_id[0] == '\0') {
            set_or_clear(&te->project_id, corr->project_id);
        } else {
            err = giza_set_str(&te->project_id, corr->project_id);
            if (err != GIZA_OK) return err;
        }
    }
    if (corr->billable >= 0) {
        te->billable = corr->billable != 0;
    }
    if (corr->note != NULL) {
        err = giza_set_str(&te->note, corr->note);
        if (err != GIZA_OK) return err;
    }
    te->revision++;

    (void)giza_time_month_of(te->start, new_month);
    if (old_month[0] != '\0') {
        err = giza_workspace_time_touch_month(ws, old_month);
        if (err != GIZA_OK) return err;
    }
    if (new_month[0] != '\0' && strcmp(new_month, old_month) != 0) {
        err = giza_workspace_time_touch_month(ws, new_month);
        if (err != GIZA_OK) return err;
    }
    return GIZA_OK;
}

static bool timestamp_seconds(const char *ts, int64_t *out) {
    char date_part[11];
    tam_date_t date;
    tam_date_t epoch = {1970, 1, 1};
    int64_t days = 0;
    int hour;
    int min;
    int sec;

    if (!giza_valid_timestamp(ts) || out == NULL) {
        return false;
    }
    memcpy(date_part, ts, 10);
    date_part[10] = '\0';
    if (!parse_ymd(date_part, &date) ||
        tam_date_diff_days(date, epoch, &days) != 0) {
        return false;
    }
    hour = (ts[11] - '0') * 10 + (ts[12] - '0');
    min = (ts[14] - '0') * 10 + (ts[15] - '0');
    sec = (ts[17] - '0') * 10 + (ts[18] - '0');
    *out = days * 86400 + (int64_t)hour * 3600 + (int64_t)min * 60 + sec;
    return true;
}

int64_t giza_time_entry_seconds(const giza_time_entry_t *te,
                                const char *now_utc) {
    int64_t start_s = 0;
    int64_t end_s = 0;
    const char *end;

    if (te == NULL || te->start == NULL ||
        !timestamp_seconds(te->start, &start_s)) {
        return -1;
    }
    end = te->end != NULL && te->end[0] != '\0' ? te->end : now_utc;
    if (end == NULL || !timestamp_seconds(end, &end_s) || end_s < start_s) {
        return -1;
    }
    return end_s - start_s;
}

void giza_time_format_duration(int64_t seconds, char *buf, size_t cap) {
    int64_t h;
    int64_t m;
    int64_t s;

    if (buf == NULL || cap == 0) {
        return;
    }
    if (seconds < 0) {
        seconds = 0;
    }
    h = seconds / 3600;
    m = (seconds % 3600) / 60;
    s = seconds % 60;
    if (h > 0) {
        snprintf(buf, cap, "%lldh%02lldmin", (long long)h, (long long)m);
    } else if (m > 0) {
        snprintf(buf, cap, "%lldmin", (long long)m);
    } else {
        snprintf(buf, cap, "%llds", (long long)s);
    }
}

static int cmp_time_entry_ptr(const void *a, const void *b) {
    const giza_time_entry_t *ea = *(const giza_time_entry_t *const *)a;
    const giza_time_entry_t *eb = *(const giza_time_entry_t *const *)b;
    int by_start = strcmp(ea->start, eb->start);

    if (by_start != 0) {
        return by_start;
    }
    return strcmp(ea->id, eb->id);
}

giza_err_t giza_time_export_select(const giza_workspace_t *ws,
                                   const char *from_ymd,
                                   const char *to_ymd,
                                   const giza_time_entry_t ***out,
                                   size_t *out_len) {
    const giza_time_entry_t **sel = NULL;
    size_t len = 0;
    size_t cap = 0;
    size_t i;

    if (ws == NULL || out == NULL || out_len == NULL ||
        (from_ymd != NULL && !giza_valid_date(from_ymd)) ||
        (to_ymd != NULL && !giza_valid_date(to_ymd)) ||
        (from_ymd != NULL && to_ymd != NULL &&
         strcmp(from_ymd, to_ymd) > 0)) {
        return GIZA_ERR_INVALID;
    }
    *out = NULL;
    *out_len = 0;
    for (i = 0; i < ws->time_entries_len; i++) {
        const giza_time_entry_t *te = &ws->time_entries[i];
        char date_part[11];

        if (te->end == NULL || te->end[0] == '\0' || te->start == NULL) {
            continue;
        }
        memcpy(date_part, te->start, 10);
        date_part[10] = '\0';
        if (from_ymd != NULL && strcmp(date_part, from_ymd) < 0) {
            continue;
        }
        if (to_ymd != NULL && strcmp(date_part, to_ymd) > 0) {
            continue;
        }
        if (len == cap) {
            size_t new_cap = cap == 0 ? 8 : cap * 2;
            const giza_time_entry_t **grown =
                realloc(sel, new_cap * sizeof *grown);

            if (grown == NULL) {
                free(sel);
                return GIZA_ERR_NOMEM;
            }
            sel = grown;
            cap = new_cap;
        }
        sel[len++] = te;
    }
    if (len > 1) {
        qsort(sel, len, sizeof *sel, cmp_time_entry_ptr);
    }
    *out = sel;
    *out_len = len;
    return GIZA_OK;
}

void giza_time_export_selection_free(const giza_time_entry_t **sel) {
    free((void *)sel);
}

static bool csv_field_needs_quotes(const char *s) {
    return s != NULL &&
           (strchr(s, ',') != NULL || strchr(s, '"') != NULL ||
            strchr(s, '\n') != NULL || strchr(s, '\r') != NULL);
}

static tam_str_t append_csv_field(tam_str_t str, const char *s) {
    tam_str_t t;
    const char *p;

    if (str == NULL) {
        return NULL;
    }
    if (s == NULL) {
        s = "";
    }
    if (!csv_field_needs_quotes(s)) {
        return tam_str_cat(str, s);
    }
    t = tam_str_cat(str, "\"");
    if (t == NULL) {
        tam_str_free(str);
        return NULL;
    }
    str = t;
    for (p = s; *p != '\0'; p++) {
        if (*p == '"') {
            t = tam_str_cat(str, "\"\"");
        } else {
            t = tam_str_cat_printf(str, "%c", *p);
        }
        if (t == NULL) {
            tam_str_free(str);
            return NULL;
        }
        str = t;
    }
    return tam_str_cat(str, "\"");
}

static giza_err_t finish_export_str(tam_str_t str, char **out) {
    size_t len;
    char *buf;

    if (str == NULL || out == NULL) {
        tam_str_free(str);
        return GIZA_ERR_NOMEM;
    }
    len = tam_str_len(str);
    buf = malloc(len + 1);
    if (buf == NULL) {
        tam_str_free(str);
        return GIZA_ERR_NOMEM;
    }
    if (len > 0) {
        memcpy(buf, str, len);
    }
    buf[len] = '\0';
    tam_str_free(str);
    *out = buf;
    return GIZA_OK;
}

giza_err_t giza_time_export_csv(const giza_time_entry_t **sel, size_t len,
                                const char *receipt_ts, char **out) {
    tam_str_t str;
    size_t i;

    if (out == NULL || !giza_valid_timestamp(receipt_ts) ||
        (sel == NULL && len > 0)) {
        return GIZA_ERR_INVALID;
    }
    *out = NULL;
    str = tam_str_new(
        "id,task_id,project_id,start,end,billable,duration_seconds,"
        "revision,exported_at,note\n");
    if (str == NULL) {
        return GIZA_ERR_NOMEM;
    }
    for (i = 0; i < len; i++) {
        const giza_time_entry_t *te = sel[i];
        char num[64];
        tam_str_t t;

        str = append_csv_field(str, te->id);
        if (str == NULL) break;
        str = tam_str_cat(str, ",");
        if (str == NULL) break;
        str = append_csv_field(str, te->task_id);
        if (str == NULL) break;
        str = tam_str_cat(str, ",");
        if (str == NULL) break;
        str = append_csv_field(str, te->project_id);
        if (str == NULL) break;
        snprintf(num, sizeof num, ",%s,%s,%s,%lld,%d,",
                 te->start, te->end != NULL ? te->end : "",
                 te->billable ? "true" : "false",
                 (long long)giza_time_entry_seconds(te, NULL), te->revision);
        t = tam_str_cat(str, num);
        if (t == NULL) {
            tam_str_free(str);
            return GIZA_ERR_NOMEM;
        }
        str = t;
        str = append_csv_field(str, receipt_ts);
        if (str == NULL) break;
        str = tam_str_cat(str, ",");
        if (str == NULL) break;
        str = append_csv_field(str, te->note);
        if (str == NULL) break;
        t = tam_str_cat(str, "\n");
        if (t == NULL) {
            tam_str_free(str);
            return GIZA_ERR_NOMEM;
        }
        str = t;
    }
    return finish_export_str(str, out);
}

static tam_str_t append_json_string(tam_str_t str, const char *s) {
    tam_str_t t;
    const unsigned char *p;

    if (str == NULL) {
        return NULL;
    }
    t = tam_str_cat(str, "\"");
    if (t == NULL) {
        tam_str_free(str);
        return NULL;
    }
    str = t;
    if (s != NULL) {
        for (p = (const unsigned char *)s; *p != '\0'; p++) {
            if (*p == '"') {
                t = tam_str_cat(str, "\\\"");
            } else if (*p == '\\') {
                t = tam_str_cat(str, "\\\\");
            } else if (*p == '\n') {
                t = tam_str_cat(str, "\\n");
            } else if (*p == '\r') {
                t = tam_str_cat(str, "\\r");
            } else if (*p == '\t') {
                t = tam_str_cat(str, "\\t");
            } else if (*p < 0x20) {
                t = tam_str_cat_printf(str, "\\u%04x", *p);
            } else {
                t = tam_str_cat_printf(str, "%c", *p);
            }
            if (t == NULL) {
                tam_str_free(str);
                return NULL;
            }
            str = t;
        }
    }
    return tam_str_cat(str, "\"");
}

static tam_str_t append_json_kv_str(tam_str_t str, const char *key,
                                    const char *val) {
    str = append_json_string(str, key);
    if (str == NULL) return NULL;
    str = tam_str_cat(str, ": ");
    if (str == NULL) return NULL;
    return append_json_string(str, val);
}

giza_err_t giza_time_export_json(const giza_time_entry_t **sel, size_t len,
                                 const char *receipt_ts, char **out) {
    tam_str_t str;
    size_t i;

    if (out == NULL || !giza_valid_timestamp(receipt_ts) ||
        (sel == NULL && len > 0)) {
        return GIZA_ERR_INVALID;
    }
    *out = NULL;
    str = tam_str_new("{\n  \"contract\": 1,\n  \"exported_at\": ");
    if (str == NULL) {
        return GIZA_ERR_NOMEM;
    }
    str = append_json_string(str, receipt_ts);
    if (str == NULL) return GIZA_ERR_NOMEM;
    str = tam_str_cat(str, ",\n  \"entries\": [");
    if (str == NULL) return GIZA_ERR_NOMEM;

    for (i = 0; i < len; i++) {
        const giza_time_entry_t *te = sel[i];
        char num[64];

        if (i > 0) {
            str = tam_str_cat(str, ",");
            if (str == NULL) return GIZA_ERR_NOMEM;
        }
        str = tam_str_cat(str, "\n    {");
        if (str == NULL) return GIZA_ERR_NOMEM;
        str = append_json_kv_str(str, "id", te->id);
        if (str == NULL) return GIZA_ERR_NOMEM;
        str = tam_str_cat(str, ", ");
        if (str == NULL) return GIZA_ERR_NOMEM;
        str = append_json_kv_str(str, "task_id", te->task_id);
        if (str == NULL) return GIZA_ERR_NOMEM;
        str = tam_str_cat(str, ", ");
        if (str == NULL) return GIZA_ERR_NOMEM;
        str = append_json_kv_str(str, "project_id", te->project_id);
        if (str == NULL) return GIZA_ERR_NOMEM;
        str = tam_str_cat(str, ", ");
        if (str == NULL) return GIZA_ERR_NOMEM;
        str = append_json_kv_str(str, "start", te->start);
        if (str == NULL) return GIZA_ERR_NOMEM;
        str = tam_str_cat(str, ", ");
        if (str == NULL) return GIZA_ERR_NOMEM;
        str = append_json_kv_str(str, "end", te->end);
        if (str == NULL) return GIZA_ERR_NOMEM;
        snprintf(num, sizeof num, ", \"billable\": %s",
                 te->billable ? "true" : "false");
        str = tam_str_cat(str, num);
        if (str == NULL) return GIZA_ERR_NOMEM;
        snprintf(num, sizeof num, ", \"duration_seconds\": %lld",
                 (long long)giza_time_entry_seconds(te, NULL));
        str = tam_str_cat(str, num);
        if (str == NULL) return GIZA_ERR_NOMEM;
        snprintf(num, sizeof num, ", \"revision\": %d", te->revision);
        str = tam_str_cat(str, num);
        if (str == NULL) return GIZA_ERR_NOMEM;
        str = tam_str_cat(str, ", ");
        if (str == NULL) return GIZA_ERR_NOMEM;
        str = append_json_kv_str(str, "exported_at", receipt_ts);
        if (str == NULL) return GIZA_ERR_NOMEM;
        str = tam_str_cat(str, ", ");
        if (str == NULL) return GIZA_ERR_NOMEM;
        str = append_json_kv_str(str, "note", te->note);
        if (str == NULL) return GIZA_ERR_NOMEM;
        str = tam_str_cat(str, "}");
        if (str == NULL) return GIZA_ERR_NOMEM;
    }
    if (len > 0) {
        str = tam_str_cat(str, "\n  ");
        if (str == NULL) return GIZA_ERR_NOMEM;
    }
    str = tam_str_cat(str, "]\n}\n");
    if (str == NULL) return GIZA_ERR_NOMEM;
    return finish_export_str(str, out);
}
