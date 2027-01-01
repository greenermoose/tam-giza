#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <tam.h>

#include "giza_model.h"
#include "giza_query.h"

static int g_failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
            g_failures++;                                                    \
            return;                                                          \
        }                                                                    \
    } while (0)

#define CHECK_EQ_STR(actual, expected)                                       \
    do {                                                                     \
        const char *a_ = (actual);                                           \
        const char *e_ = (expected);                                         \
        if (a_ == NULL || e_ == NULL || strcmp(a_, e_) != 0) {               \
            fprintf(stderr, "FAIL %s:%d: got '%s', expected '%s'\n",         \
                    __FILE__, __LINE__, a_ ? a_ : "(null)",                  \
                    e_ ? e_ : "(null)");                                     \
            g_failures++;                                                    \
            return;                                                          \
        }                                                                    \
    } while (0)

typedef struct {
    const char *id;
    const char *title;
    giza_task_state_t state;
    const char *project_id;
    const char *priority;
    const char *scheduled;
    const char *due;
    const char *wait_until;
    const char *waiting_on;
    const char *resume_note;
    const char *created_at;
    const char *updated_at;
    const char *const *blocked_by;
    const char *const *tags;
    bool archived;
    int format_version;
    bool read_only;
    const char *milestone_id;
    const char *repeat_rule;
    const char *repeat_anchor;
    const char *repeat_of;
    const char *completed_at;
} task_spec_t;

static giza_task_t *add_spec(giza_workspace_t *ws, const task_spec_t *s) {
    giza_task_t t;
    giza_task_t *out = NULL;

    giza_task_init(&t);
    if (giza_set_str(&t.id, s->id) != GIZA_OK ||
        giza_set_str(&t.title, s->title) != GIZA_OK ||
        giza_set_str(&t.project_id, s->project_id) != GIZA_OK ||
        giza_set_str(&t.scheduled, s->scheduled) != GIZA_OK ||
        giza_set_str(&t.due, s->due) != GIZA_OK ||
        giza_set_str(&t.wait_until, s->wait_until) != GIZA_OK ||
        giza_set_str(&t.waiting_on, s->waiting_on) != GIZA_OK ||
        giza_set_str(&t.resume_note, s->resume_note) != GIZA_OK ||
        giza_set_str(&t.created_at, s->created_at ? s->created_at
                                                  : "2026-12-01T00:00:00Z") != GIZA_OK ||
        giza_set_str(&t.updated_at, s->updated_at ? s->updated_at
                                                  : "2026-12-30T00:00:00Z") != GIZA_OK) {
        giza_task_free(&t);
        return NULL;
    }
    t.state = s->state;
    if (s->priority != NULL && !giza_priority_from_str(s->priority, &t.priority)) {
        giza_task_free(&t);
        return NULL;
    }
    t.archived = s->archived;
    t.format_version = s->format_version ? s->format_version : 1;
    t.read_only = s->read_only;
    if (giza_set_str(&t.milestone_id, s->milestone_id) != GIZA_OK) {
        giza_task_free(&t);
        return NULL;
    }
    if (giza_set_str(&t.repeat_anchor, s->repeat_anchor) != GIZA_OK ||
        giza_set_str(&t.repeat_of, s->repeat_of) != GIZA_OK ||
        giza_set_str(&t.completed_at, s->completed_at) != GIZA_OK) {
        giza_task_free(&t);
        return NULL;
    }
    if (s->repeat_rule != NULL &&
        !giza_repeat_from_str(s->repeat_rule, &t.repeat)) {
        giza_task_free(&t);
        return NULL;
    }
    for (size_t i = 0; s->blocked_by != NULL && s->blocked_by[i] != NULL; i++) {
        if (giza_str_list_push(&t.blocked_by, s->blocked_by[i],
                               strlen(s->blocked_by[i])) != GIZA_OK) {
            giza_task_free(&t);
            return NULL;
        }
    }
    for (size_t i = 0; s->tags != NULL && s->tags[i] != NULL; i++) {
        if (giza_str_list_push(&t.tags, s->tags[i],
                               strlen(s->tags[i])) != GIZA_OK) {
            giza_task_free(&t);
            return NULL;
        }
    }
    if (giza_workspace_add_task(ws, &t, &out) != GIZA_OK) {
        giza_task_free(&t);
        return NULL;
    }
    return out;
}

static giza_project_t *add_project(giza_workspace_t *ws, const char *id,
                                   const char *slug, const char *name,
                                   int wip_limit) {
    giza_project_t p;
    giza_project_t *out = NULL;

    giza_project_init(&p);
    if (giza_set_str(&p.id, id) != GIZA_OK ||
        giza_set_str(&p.slug, slug) != GIZA_OK ||
        giza_set_str(&p.name, name) != GIZA_OK ||
        giza_set_str(&p.created_at, "2026-12-01T00:00:00Z") != GIZA_OK ||
        giza_set_str(&p.updated_at, "2026-12-30T00:00:00Z") != GIZA_OK) {
        giza_project_free(&p);
        return NULL;
    }
    p.wip_limit = wip_limit;
    if (giza_workspace_add_project(ws, &p, &out) != GIZA_OK) {
        giza_project_free(&p);
        return NULL;
    }
    return out;
}

static bool has_id(const giza_query_result_t *res, const char *id) {
    for (size_t i = 0; i < res->len; i++) {
        if (strcmp(res->items[i].task->id, id) == 0) {
            return true;
        }
    }
    return false;
}

static const giza_task_row_t *find_row(const giza_query_result_t *res,
                                       const char *id) {
    for (size_t i = 0; i < res->len; i++) {
        if (strcmp(res->items[i].task->id, id) == 0) {
            return &res->items[i];
        }
    }
    return NULL;
}

static void test_open_and_next_id(void) {
    giza_workspace_t ws;
    char id[32];

    giza_workspace_init(&ws);
    CHECK(giza_task_is_open(NULL) == false);
    CHECK(giza_workspace_next_task_id(&ws, "2026-12-31", id) == GIZA_OK);
    CHECK_EQ_STR(id, "t-20261231-0001");
    CHECK(giza_workspace_next_task_id(&ws, "not-a-date", id) == GIZA_ERR_INVALID);

    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-20261231-0001", .title = "A", .state = GIZA_TASK_NEXT}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-20261231-0004", .title = "B", .state = GIZA_TASK_SOMEDAY,
        .archived = true}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-20270101-0009", .title = "C", .state = GIZA_TASK_NEXT}) != NULL);
    CHECK(giza_workspace_next_task_id(&ws, "2026-12-31", id) == GIZA_OK);
    CHECK_EQ_STR(id, "t-20261231-0005");
    CHECK(giza_workspace_next_task_id(&ws, "2027-01-01", id) == GIZA_OK);
    CHECK_EQ_STR(id, "t-20270101-0010");
    CHECK(giza_task_is_open(giza_workspace_find_task_const(&ws, "t-20261231-0001")));
    CHECK(!giza_task_is_open(add_spec(&ws, &(task_spec_t){
        .id = "t-20261231-0099", .title = "Done", .state = GIZA_TASK_DONE})));
    giza_workspace_free(&ws);
}

static void test_waiting_reasons(void) {
    giza_workspace_t ws;
    const char *const blockers_ab[] = { "A", "B", NULL };
    const char *const blockers_broken[] = { "A", "MISSING-1", NULL };
    const char *const blockers_done[] = { "DONE-1", NULL };
    giza_wait_info_t info;

    giza_workspace_init(&ws);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "A", .title = "Blocker A", .state = GIZA_TASK_NEXT}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "B", .title = "Blocker B", .state = GIZA_TASK_DOING}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "DONE-1", .title = "Finished", .state = GIZA_TASK_DONE}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "T-STATE", .title = "Explicit", .state = GIZA_TASK_WAITING,
        .waiting_on = "Sam"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "T-DATE", .title = "Deferred", .state = GIZA_TASK_NEXT,
        .wait_until = "2027-01-02"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "T-BLOCK", .title = "Two blockers", .state = GIZA_TASK_NEXT,
        .blocked_by = blockers_ab}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "T-BROKEN", .title = "Broken link", .state = GIZA_TASK_NEXT,
        .blocked_by = blockers_broken}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "T-DONE-BLOCK", .title = "Done blocker", .state = GIZA_TASK_NEXT,
        .blocked_by = blockers_done}) != NULL);

    CHECK(giza_task_eval_wait(&ws, giza_workspace_find_task_const(&ws, "T-STATE"),
                              "2027-01-01", &info) == GIZA_OK);
    CHECK(info.reasons == GIZA_WAIT_STATE);
    giza_wait_info_free(&info);

    CHECK(giza_task_eval_wait(&ws, giza_workspace_find_task_const(&ws, "T-DATE"),
                              "2027-01-01", &info) == GIZA_OK);
    CHECK(info.reasons == GIZA_WAIT_DATE);
    giza_wait_info_free(&info);
    /* wait_until == today is not deferred. */
    CHECK(giza_task_eval_wait(&ws, giza_workspace_find_task_const(&ws, "T-DATE"),
                              "2027-01-02", &info) == GIZA_OK);
    CHECK(info.reasons == GIZA_WAIT_NONE);
    giza_wait_info_free(&info);

    CHECK(giza_task_eval_wait(&ws, giza_workspace_find_task_const(&ws, "T-BLOCK"),
                              "2027-01-01", &info) == GIZA_OK);
    CHECK(info.reasons == GIZA_WAIT_BLOCKED);
    CHECK(info.open_blockers.len == 2);
    giza_wait_info_free(&info);

    CHECK(giza_task_eval_wait(&ws, giza_workspace_find_task_const(&ws, "T-BROKEN"),
                              "2027-01-01", &info) == GIZA_OK);
    CHECK(info.reasons == (GIZA_WAIT_BLOCKED | GIZA_WAIT_BROKEN_LINK));
    CHECK(info.open_blockers.len == 1);
    CHECK(info.missing_blockers.len == 1);
    CHECK_EQ_STR(info.missing_blockers.items[0], "MISSING-1");
    giza_wait_info_free(&info);

    CHECK(giza_task_eval_wait(&ws, giza_workspace_find_task_const(&ws, "T-DONE-BLOCK"),
                              "2027-01-01", &info) == GIZA_OK);
    CHECK(info.reasons == GIZA_WAIT_NONE);
    giza_wait_info_free(&info);

    CHECK(giza_task_eval_wait(&ws, giza_workspace_find_task_const(&ws, "DONE-1"),
                              "2027-01-01", &info) == GIZA_OK);
    CHECK(info.reasons == GIZA_WAIT_NONE);
    giza_wait_info_free(&info);
    giza_workspace_free(&ws);
}

static void test_blocking_resolution(void) {
    giza_workspace_t ws;
    const char *const blockers_ab[] = { "A", "B", NULL };
    const char *const blockers_c[] = { "C", NULL };
    giza_str_list_t unblocked;

    giza_workspace_init(&ws);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "A", .title = "A", .state = GIZA_TASK_NEXT}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "B", .title = "B", .state = GIZA_TASK_NEXT}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "C", .title = "C", .state = GIZA_TASK_DONE}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "DEP", .title = "Dependent", .state = GIZA_TASK_NEXT,
        .blocked_by = blockers_ab}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "DEFERRED", .title = "Also deferred", .state = GIZA_TASK_NEXT,
        .blocked_by = blockers_c, .wait_until = "2027-02-01"}) != NULL);

    memset(&unblocked, 0, sizeof unblocked);
    CHECK(giza_find_unblocked_by(&ws, "A", "2027-01-01", &unblocked) == GIZA_OK);
    CHECK(unblocked.len == 0);
    giza_str_list_free(&unblocked);

    CHECK(giza_task_set_state(giza_workspace_find_task(&ws, "B"),
                              GIZA_TASK_DONE,
                              "2027-01-01T00:00:00Z") == GIZA_OK);
    memset(&unblocked, 0, sizeof unblocked);
    CHECK(giza_find_unblocked_by(&ws, "B", "2027-01-01", &unblocked) == GIZA_OK);
    CHECK(unblocked.len == 0); /* A is still open */
    giza_str_list_free(&unblocked);

    /* Cancel A once B is done: A was the last open blocker for DEP. */
    CHECK(giza_task_set_state(giza_workspace_find_task(&ws, "A"),
                              GIZA_TASK_CANCELLED,
                              "2027-01-01T00:00:00Z") == GIZA_OK);
    memset(&unblocked, 0, sizeof unblocked);
    CHECK(giza_find_unblocked_by(&ws, "A", "2027-01-01", &unblocked) == GIZA_OK);
    CHECK(unblocked.len == 1);
    CHECK_EQ_STR(unblocked.items[0], "DEP");
    giza_str_list_free(&unblocked);

    /* Completing C does not unblock DEFERRED because wait_until is in future. */
    memset(&unblocked, 0, sizeof unblocked);
    CHECK(giza_find_unblocked_by(&ws, "C", "2027-01-01", &unblocked) == GIZA_OK);
    CHECK(unblocked.len == 0);
    giza_str_list_free(&unblocked);

    giza_workspace_free(&ws);
}

static void test_views_and_midnight(void) {
    giza_workspace_t ws;
    giza_query_filter_t filter;
    giza_query_result_t res;

    giza_workspace_init(&ws);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "INBOX-1", .title = "Capture", .state = GIZA_TASK_INBOX}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "DOING-1", .title = "Active", .state = GIZA_TASK_DOING}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "SCHED-1", .title = "Scheduled tomorrow", .state = GIZA_TASK_NEXT,
        .scheduled = "2027-01-01"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "DUE-1", .title = "Due tomorrow", .state = GIZA_TASK_NEXT,
        .due = "2027-01-01"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "WAIT-1", .title = "Wait until tomorrow", .state = GIZA_TASK_NEXT,
        .wait_until = "2027-01-01"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "DONE-1", .title = "Finished", .state = GIZA_TASK_DONE}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "LEAP-1", .title = "Leap day", .state = GIZA_TASK_NEXT,
        .due = "2024-02-29"}) != NULL);

    memset(&filter, 0, sizeof filter);
    filter.today = "2026-12-31";
    filter.stale_days = -1;
    CHECK(giza_query_tasks(&ws, GIZA_VIEW_INBOX, &filter, &res) == GIZA_OK);
    CHECK(res.len == 1 && has_id(&res, "INBOX-1"));
    giza_query_result_free(&res);

    CHECK(giza_query_tasks(&ws, GIZA_VIEW_TODAY, &filter, &res) == GIZA_OK);
    CHECK(res.len == 2 && has_id(&res, "DOING-1") && has_id(&res, "LEAP-1"));
    CHECK_EQ_STR(res.items[0].task->id, "DOING-1");
    giza_query_result_free(&res);

    CHECK(giza_query_tasks(&ws, GIZA_VIEW_NEXT, &filter, &res) == GIZA_OK);
    CHECK(res.len == 4 && has_id(&res, "DOING-1") &&
          has_id(&res, "SCHED-1") && has_id(&res, "DUE-1") &&
          has_id(&res, "LEAP-1") && !has_id(&res, "WAIT-1"));
    giza_query_result_free(&res);

    CHECK(giza_query_tasks(&ws, GIZA_VIEW_WAITING, &filter, &res) == GIZA_OK);
    CHECK(res.len == 1 && has_id(&res, "WAIT-1"));
    giza_query_result_free(&res);

    /* Across midnight: due/scheduled/wait_until on 2027-01-01 become active. */
    filter.today = "2027-01-01";
    CHECK(giza_query_tasks(&ws, GIZA_VIEW_TODAY, &filter, &res) == GIZA_OK);
    CHECK(res.len == 4);
    CHECK(has_id(&res, "DOING-1") && has_id(&res, "SCHED-1") &&
          has_id(&res, "DUE-1") && !has_id(&res, "WAIT-1"));
    giza_query_result_free(&res);

    CHECK(giza_query_tasks(&ws, GIZA_VIEW_WAITING, &filter, &res) == GIZA_OK);
    CHECK(res.len == 0);
    giza_query_result_free(&res);

    CHECK(giza_query_tasks(&ws, GIZA_VIEW_NEXT, &filter, &res) == GIZA_OK);
    CHECK(res.len == 5 && has_id(&res, "DOING-1") && has_id(&res, "SCHED-1") &&
          has_id(&res, "DUE-1") && has_id(&res, "WAIT-1"));
    giza_query_result_free(&res);

    filter.today = "2024-02-29";
    CHECK(giza_query_tasks(&ws, GIZA_VIEW_TODAY, &filter, &res) == GIZA_OK);
    CHECK(res.len == 2 && has_id(&res, "DOING-1") && has_id(&res, "LEAP-1"));
    CHECK(find_row(&res, "LEAP-1")->due_today);
    giza_query_result_free(&res);

    filter.today = "2024-03-01";
    CHECK(giza_query_tasks(&ws, GIZA_VIEW_TODAY, &filter, &res) == GIZA_OK);
    CHECK(res.len == 2 && find_row(&res, "LEAP-1")->overdue);
    giza_query_result_free(&res);

    CHECK(giza_query_tasks(&ws, GIZA_VIEW_ALL, &filter, &res) == GIZA_OK);
    CHECK(!has_id(&res, "DONE-1"));
    giza_query_result_free(&res);
    filter.include_closed = true;
    CHECK(giza_query_tasks(&ws, GIZA_VIEW_ALL, &filter, &res) == GIZA_OK);
    CHECK(has_id(&res, "DONE-1"));
    giza_query_result_free(&res);

    filter.today = "bad-date";
    CHECK(giza_query_tasks(&ws, GIZA_VIEW_TODAY, &filter, &res)
          == GIZA_ERR_INVALID);
    giza_workspace_free(&ws);
}

static void test_stale_and_aging(void) {
    giza_workspace_t ws;
    giza_query_filter_t filter;
    giza_query_result_t res;
    const giza_task_row_t *row;

    giza_workspace_init(&ws);
    ws.stale_days = 10;
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "AGE-10", .title = "Exactly 10", .state = GIZA_TASK_NEXT,
        .updated_at = "2026-12-21T12:00:00Z"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "AGE-11", .title = "11 days", .state = GIZA_TASK_NEXT,
        .updated_at = "2026-12-20T23:59:59Z"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "FUTURE", .title = "Future timestamp", .state = GIZA_TASK_NEXT,
        .updated_at = "2027-01-01T00:00:00Z"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "NO-TS", .title = "Bad timestamp", .state = GIZA_TASK_NEXT,
        .updated_at = "not-a-timestamp"}) != NULL);

    memset(&filter, 0, sizeof filter);
    filter.today = "2026-12-31";
    filter.stale_days = -1;
    CHECK(giza_query_tasks(&ws, GIZA_VIEW_STALE, &filter, &res) == GIZA_OK);
    CHECK(res.len == 1 && has_id(&res, "AGE-11"));
    CHECK_EQ_STR(res.items[0].task->id, "AGE-11");
    giza_query_result_free(&res);

    CHECK(giza_query_tasks(&ws, GIZA_VIEW_ALL, &filter, &res) == GIZA_OK);
    row = find_row(&res, "AGE-10");
    CHECK(row != NULL && row->age_days == 10 && !row->stale);
    row = find_row(&res, "AGE-11");
    CHECK(row != NULL && row->age_days == 11 && row->stale);
    row = find_row(&res, "FUTURE");
    CHECK(row != NULL && row->age_days == 0);
    row = find_row(&res, "NO-TS");
    CHECK(row != NULL && row->age_days == -1);
    giza_query_result_free(&res);

    filter.stale_days = 0;
    CHECK(giza_query_tasks(&ws, GIZA_VIEW_STALE, &filter, &res) == GIZA_OK);
    CHECK(res.len == 0);
    giza_query_result_free(&res);

    giza_workspace_free(&ws);
}

static void test_search_and_filters(void) {
    giza_workspace_t ws;
    const char *const tags[] = { "Client-A", "ops", NULL };
    giza_query_filter_t filter;
    giza_query_result_t res;

    giza_workspace_init(&ws);
    add_project(&ws, "P1", "harbor-roasters", "Harbor Roasters", -1);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "T-1", .title = "Send quote", .state = GIZA_TASK_NEXT,
        .project_id = "P1", .priority = "high",
        .resume_note = "Draft in quotes", .waiting_on = "Sam to approve",
        .tags = tags}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "T-2", .title = "Buy paper", .state = GIZA_TASK_DONE,
        .resume_note = "quotes from store"}) != NULL);

    memset(&filter, 0, sizeof filter);
    filter.today = "2026-12-31";
    filter.stale_days = -1;
    filter.search = "QUOTES";
    CHECK(giza_query_tasks(&ws, GIZA_VIEW_SEARCH, &filter, &res) == GIZA_OK);
    CHECK(res.len == 1 && has_id(&res, "T-1"));
    giza_query_result_free(&res);

    filter.include_closed = true;
    CHECK(giza_query_tasks(&ws, GIZA_VIEW_SEARCH, &filter, &res) == GIZA_OK);
    CHECK(res.len == 2);
    giza_query_result_free(&res);
    filter.include_closed = false;
    filter.search = NULL;

    filter.project_ref = "harbor-roasters";
    CHECK(giza_query_tasks(&ws, GIZA_VIEW_ALL, &filter, &res) == GIZA_OK);
    CHECK(res.len == 1 && has_id(&res, "T-1"));
    giza_query_result_free(&res);
    filter.project_ref = NULL;

    filter.tag = "CLIENT-A";
    CHECK(giza_query_tasks(&ws, GIZA_VIEW_ALL, &filter, &res) == GIZA_OK);
    CHECK(res.len == 1 && has_id(&res, "T-1"));
    giza_query_result_free(&res);
    filter.tag = NULL;

    filter.has_state = true;
    filter.state = GIZA_TASK_DONE;
    CHECK(giza_query_tasks(&ws, GIZA_VIEW_ALL, &filter, &res) == GIZA_OK);
    CHECK(res.len == 0);
    filter.include_closed = true;
    CHECK(giza_query_tasks(&ws, GIZA_VIEW_ALL, &filter, &res) == GIZA_OK);
    CHECK(res.len == 1 && has_id(&res, "T-2"));
    giza_query_result_free(&res);

    giza_workspace_free(&ws);
}

static void test_projects_and_wip(void) {
    giza_workspace_t ws;
    giza_project_list_t list;
    const giza_project_row_t *row;

    giza_workspace_init(&ws);
    ws.default_wip_limit = 3;
    add_project(&ws, "P1", "alpha", "Alpha", -1);
    add_project(&ws, "P2", "beta", "Beta", 0);
    add_project(&ws, "P3", "gamma", "Gamma", 1);
    add_project(&ws, "P4", "delta", "Delta", -1);

    for (int i = 0; i < 4; i++) {
        char id[32];
        snprintf(id, sizeof id, "D%d", i);
        CHECK(add_spec(&ws, &(task_spec_t){
            .id = id, .title = "Doing", .state = GIZA_TASK_DOING,
            .project_id = i < 2 ? "P1" : (i == 2 ? "P2" : "P3")}) != NULL);
    }
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "N1", .title = "Next", .state = GIZA_TASK_NEXT,
        .project_id = "P1"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "F1", .title = "Finished", .state = GIZA_TASK_DONE,
        .project_id = "P1"}) != NULL);

    CHECK(giza_query_wip(&ws).count == 4);
    CHECK(giza_query_wip(&ws).exceeded);
    ws.default_wip_limit = 0;
    CHECK(!giza_query_wip(&ws).exceeded);
    ws.default_wip_limit = 3;

    CHECK(giza_query_projects(&ws, "2026-12-31", -1, &list) == GIZA_OK);
    CHECK(list.len == 4);
    CHECK_EQ_STR(list.items[0].project->slug, "alpha");
    CHECK_EQ_STR(list.items[1].project->slug, "beta");
    CHECK_EQ_STR(list.items[2].project->slug, "delta");
    CHECK_EQ_STR(list.items[3].project->slug, "gamma");

    row = &list.items[0]; /* alpha: limit 3, 2 doing */
    CHECK(row->doing_count == 2 && row->next_count == 1 &&
          row->done_count == 1 && row->open_count == 3);
    CHECK(row->wip.limit == 3 && !row->wip.exceeded);

    row = &list.items[1]; /* beta: limit 0 disables */
    CHECK(row->doing_count == 1 && row->wip.limit == 0 && !row->wip.exceeded);

    row = &list.items[3]; /* gamma: limit 1, 1 doing */
    CHECK(row->doing_count == 1 && row->wip.limit == 1 && !row->wip.exceeded);

    giza_project_list_free(&list);
    giza_workspace_free(&ws);
}

static void test_workspace_check(void) {
    giza_workspace_t ws;
    giza_check_report_t report;
    const char *const cycle_b[] = { "C", NULL };
    const char *const cycle_c[] = { "B", NULL };
    const char *const broken[] = { "MISSING", NULL };
    bool seen[GIZA_ISSUE_ARCHIVED_OPEN + 1] = { false };

    giza_workspace_init(&ws);
    ws.config_read_only = true;
    ws.format_version = 2;
    CHECK(giza_str_list_push(&ws.stray_tmps, "tasks/x.tmp.99", 14) == GIZA_OK);
    CHECK(giza_str_list_push(&ws.warnings, "loader warning", 14) == GIZA_OK);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "B", .title = "Cycle B", .state = GIZA_TASK_NEXT,
        .blocked_by = cycle_b}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "C", .title = "Cycle C", .state = GIZA_TASK_NEXT,
        .blocked_by = cycle_c}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "BROKEN", .title = "Broken", .state = GIZA_TASK_NEXT,
        .project_id = "P-NO", .blocked_by = broken}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "ARCH", .title = "Archived open", .state = GIZA_TASK_NEXT,
        .archived = true}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "NEWFMT", .title = "Future format", .state = GIZA_TASK_NEXT,
        .format_version = 2, .read_only = true}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "BROKENMS", .title = "Broken milestone",
        .state = GIZA_TASK_NEXT, .milestone_id = "M-NO"}) != NULL);

    CHECK(giza_workspace_check(&ws, "2026-12-31", &report) == GIZA_OK);
    CHECK(report.issues_len >= 8);
    for (size_t i = 0; i < report.issues_len; i++) {
        if (report.issues[i].kind <= GIZA_ISSUE_ARCHIVED_OPEN) {
            seen[report.issues[i].kind] = true;
        }
    }
    for (size_t k = 0; k <= GIZA_ISSUE_ARCHIVED_OPEN; k++) {
        CHECK(seen[k]);
    }
    giza_check_report_free(&report);
    giza_workspace_free(&ws);
}

static void test_deterministic_ordering(void) {
    giza_workspace_t ws;
    giza_query_filter_t filter;
    giza_query_result_t res;

    giza_workspace_init(&ws);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "T-4", .title = "Due later", .state = GIZA_TASK_NEXT,
        .due = "2027-01-05", .priority = "high"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "T-3", .title = "Due sooner", .state = GIZA_TASK_NEXT,
        .due = "2027-01-02", .priority = "low"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "T-2", .title = "Doing later due", .state = GIZA_TASK_DOING,
        .due = "2027-01-09"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "T-1", .title = "High prio no due", .state = GIZA_TASK_NEXT,
        .scheduled = "2027-01-01", .priority = "high"}) != NULL);

    memset(&filter, 0, sizeof filter);
    filter.today = "2027-01-10";
    filter.stale_days = -1;
    CHECK(giza_query_tasks(&ws, GIZA_VIEW_TODAY, &filter, &res) == GIZA_OK);
    CHECK(res.len == 4);
    CHECK_EQ_STR(res.items[0].task->id, "T-2"); /* doing first */
    CHECK_EQ_STR(res.items[1].task->id, "T-3"); /* earliest due */
    CHECK_EQ_STR(res.items[2].task->id, "T-4"); /* next due */
    CHECK_EQ_STR(res.items[3].task->id, "T-1"); /* no due last */
    giza_query_result_free(&res);

    CHECK(giza_query_tasks(&ws, GIZA_VIEW_NEXT, &filter, &res) == GIZA_OK);
    CHECK(res.len == 4);
    CHECK_EQ_STR(res.items[0].task->id, "T-2"); /* doing first */
    CHECK_EQ_STR(res.items[1].task->id, "T-4"); /* high prio before low */
    CHECK_EQ_STR(res.items[2].task->id, "T-1"); /* high prio, id order */
    CHECK_EQ_STR(res.items[3].task->id, "T-3"); /* low prio */
    giza_query_result_free(&res);
    giza_workspace_free(&ws);
}

static giza_milestone_t *add_milestone_spec(giza_workspace_t *ws,
                                             const char *id,
                                             const char *project_id,
                                             const char *name,
                                             const char *baseline,
                                             const char *target,
                                             giza_milestone_status_t status) {
    giza_milestone_t ms;
    giza_milestone_t *out = NULL;

    giza_milestone_init(&ms);
    if (giza_set_str(&ms.id, id) != GIZA_OK ||
        giza_set_str(&ms.project_id, project_id) != GIZA_OK ||
        giza_set_str(&ms.name, name) != GIZA_OK ||
        giza_set_str(&ms.baseline_date, baseline) != GIZA_OK ||
        giza_set_str(&ms.target_date, target) != GIZA_OK) {
        giza_milestone_free(&ms);
        return NULL;
    }
    ms.status = status;
    if (giza_workspace_add_milestone(ws, &ms, &out) != GIZA_OK) {
        giza_milestone_free(&ms);
        return NULL;
    }
    return out;
}

static void test_recurrence_next(void) {
    giza_workspace_t ws;
    char sched[11], due[11];
    const giza_task_t *t;

    giza_workspace_init(&ws);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-monthly", .title = "Monthly", .state = GIZA_TASK_NEXT,
        .scheduled = "2027-01-31", .due = "2027-02-02",
        .repeat_rule = "fixed 1mo"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-weekly", .title = "Weekly", .state = GIZA_TASK_NEXT,
        .scheduled = "2027-01-01", .repeat_rule = "fixed 1w"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-after", .title = "After", .state = GIZA_TASK_NEXT,
        .scheduled = "2027-01-01", .repeat_rule = "after-done 7d"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-after-mo", .title = "AfterMo", .state = GIZA_TASK_NEXT,
        .scheduled = "2027-01-01", .repeat_rule = "after-done 1mo"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-due-only", .title = "DueOnly", .state = GIZA_TASK_NEXT,
        .due = "2027-01-05", .repeat_rule = "fixed 7d"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-plain", .title = "Plain", .state = GIZA_TASK_NEXT,
        .scheduled = "2027-01-01"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-nodate", .title = "NoDate", .state = GIZA_TASK_NEXT,
        .repeat_rule = "fixed 7d"}) != NULL);

    /* Jan 31 + 1mo clamps to Feb 28; the +2d due offset follows. */
    t = giza_workspace_find_task_const(&ws, "t-monthly");
    CHECK(giza_repeat_next(t, "2027-01-31", sched, due) == GIZA_OK);
    CHECK_EQ_STR(sched, "2027-02-28");
    CHECK_EQ_STR(due, "2027-03-02");
    /* Completing on Feb 28: next is Mar 31 (anchor day, no drift). */
    CHECK(giza_repeat_next(t, "2027-02-28", sched, due) == GIZA_OK);
    CHECK_EQ_STR(sched, "2027-03-31");
    CHECK_EQ_STR(due, "2027-04-02");

    /* B1: the clamped Feb 28 successor carries the Jan 31 anchor, so
     * completing it still lands on Mar 31, not Mar 28. */
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-anchored", .title = "Anchored", .state = GIZA_TASK_NEXT,
        .scheduled = "2027-02-28", .due = "2027-03-02",
        .repeat_rule = "fixed 1mo", .repeat_anchor = "2027-01-31"}) != NULL);
    t = giza_workspace_find_task_const(&ws, "t-anchored");
    CHECK(giza_repeat_next(t, "2027-02-28", sched, due) == GIZA_OK);
    CHECK_EQ_STR(sched, "2027-03-31");
    CHECK_EQ_STR(due, "2027-04-02");

    /* The refresh helper anchors a new rule and clears it when off. */
    {
        giza_task_t *m =
            giza_workspace_find_task(&ws, "t-anchored");

        CHECK(m != NULL);
        CHECK(giza_task_refresh_repeat_anchor(m) == GIZA_OK);
        CHECK_EQ_STR(m->repeat_anchor, "2027-02-28");
        memset(&m->repeat, 0, sizeof m->repeat);
        CHECK(giza_task_refresh_repeat_anchor(m) == GIZA_OK);
        CHECK(m->repeat_anchor == NULL);
    }

    /* Missed occurrences collapse: Jan 8/15 are past, next is Jan 22. */
    t = giza_workspace_find_task_const(&ws, "t-weekly");
    CHECK(giza_repeat_next(t, "2027-01-20", sched, due) == GIZA_OK);
    CHECK_EQ_STR(sched, "2027-01-22");

    t = giza_workspace_find_task_const(&ws, "t-after");
    CHECK(giza_repeat_next(t, "2027-01-10", sched, due) == GIZA_OK);
    CHECK_EQ_STR(sched, "2027-01-17");

    t = giza_workspace_find_task_const(&ws, "t-after-mo");
    CHECK(giza_repeat_next(t, "2027-01-31", sched, due) == GIZA_OK);
    CHECK_EQ_STR(sched, "2027-02-28");

    t = giza_workspace_find_task_const(&ws, "t-due-only");
    CHECK(giza_repeat_next(t, "2027-01-05", sched, due) == GIZA_OK);
    CHECK_EQ_STR(sched, "");
    CHECK_EQ_STR(due, "2027-01-12");

    t = giza_workspace_find_task_const(&ws, "t-plain");
    CHECK(giza_repeat_next(t, "2027-01-01", sched, due) == GIZA_ERR_INVALID);
    t = giza_workspace_find_task_const(&ws, "t-nodate");
    CHECK(giza_repeat_next(t, "2027-01-01", sched, due) == GIZA_ERR_INVALID);

    /* Milestone IDs follow the same dated sequence shape. */
    {
        char mid[32];

        CHECK(giza_workspace_next_milestone_id(&ws, "2027-01-31", mid)
              == GIZA_OK);
        CHECK_EQ_STR(mid, "m-20270131-0001");
        CHECK(add_milestone_spec(&ws, "m-20270131-0001", NULL, "M", NULL,
                                 NULL, GIZA_MILESTONE_OPEN) != NULL);
        CHECK(giza_workspace_next_milestone_id(&ws, "2027-01-31", mid)
              == GIZA_OK);
        CHECK_EQ_STR(mid, "m-20270131-0002");
    }
    giza_workspace_free(&ws);
}

static void test_recurrence_spawn(void) {
    giza_workspace_t ws;
    const char *const tags[] = { "billing", NULL };
    const char *const blockers[] = { "t-other", NULL };
    char successor_id[32] = "unset";
    giza_task_t *task;
    const giza_task_t *succ;
    size_t before;

    giza_workspace_init(&ws);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-other", .title = "Other", .state = GIZA_TASK_NEXT}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-20270131-0001", .title = "Submit timesheet",
        .state = GIZA_TASK_DOING, .scheduled = "2027-01-31",
        .due = "2027-02-02", .resume_note = "half done",
        .milestone_id = "m-20270131-0001", .repeat_rule = "fixed 1mo",
        .repeat_anchor = "2027-01-31",
        .blocked_by = blockers, .tags = tags}) != NULL);

    task = giza_workspace_find_task(&ws, "t-20270131-0001");
    CHECK(task != NULL);
    CHECK(giza_set_str(&task->body, "started in the old notebook") == GIZA_OK);
    before = ws.tasks_len;
    CHECK(giza_task_complete_with_recurrence(&ws, task,
                                             "2027-01-31T10:00:00Z",
                                             "2027-01-31",
                                             successor_id) == GIZA_OK);
    CHECK(successor_id[0] != '\0');
    CHECK(ws.tasks_len == before + 1);

    task = giza_workspace_find_task(&ws, "t-20270131-0001");
    CHECK(task != NULL && task->state == GIZA_TASK_DONE);
    succ = giza_workspace_find_task_const(&ws, successor_id);
    CHECK(succ != NULL);
    if (succ != NULL) {
        CHECK(succ->state == GIZA_TASK_NEXT);
        CHECK_EQ_STR(succ->title, "Submit timesheet");
        CHECK_EQ_STR(succ->scheduled, "2027-02-28");
        CHECK_EQ_STR(succ->due, "2027-03-02");
        CHECK(succ->repeat.mode == GIZA_REPEAT_FIXED);
        CHECK(succ->repeat.count == 1 && succ->repeat.unit == 'm');
        CHECK_EQ_STR(succ->repeat_anchor, "2027-01-31");
        CHECK_EQ_STR(succ->repeat_of, "t-20270131-0001");
        CHECK_EQ_STR(succ->milestone_id, "m-20270131-0001");
        CHECK(succ->tags.len == 1);
        CHECK_EQ_STR(succ->tags.items[0], "billing");
        CHECK(succ->blocked_by.len == 0);
        CHECK(succ->resume_note == NULL);
        CHECK(succ->body == NULL);
        CHECK(succ->completed_at == NULL);
    }

    /* Completing the already-done original must not spawn a second one.
     * The caller saved the successor by now, as every front end does. */
    {
        giza_task_t *saved_succ =
            giza_workspace_find_task(&ws, successor_id);

        CHECK(saved_succ != NULL);
        saved_succ->dirty = false;
    }
    successor_id[0] = 'x';
    CHECK(giza_task_complete_with_recurrence(&ws, task,
                                             "2027-01-31T11:00:00Z",
                                             "2027-01-31",
                                             successor_id) == GIZA_OK);
    CHECK_EQ_STR(successor_id, "");
    CHECK(ws.tasks_len == before + 1);

    /* A legacy unclamped task without repeat_anchor seeds its successor's
     * anchor from scheduled (else due), so the series does not drift. */
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-legacy-jan31", .title = "Legacy", .state = GIZA_TASK_NEXT,
        .scheduled = "2027-01-31", .due = "2027-02-02",
        .repeat_rule = "fixed 1mo"}) != NULL);
    task = giza_workspace_find_task(&ws, "t-legacy-jan31");
    CHECK(task != NULL);
    CHECK(giza_task_complete_with_recurrence(&ws, task,
                                             "2027-01-31T12:00:00Z",
                                             "2027-01-31",
                                             successor_id) == GIZA_OK);
    succ = giza_workspace_find_task_const(&ws, successor_id);
    CHECK(succ != NULL);
    if (succ != NULL) {
        CHECK_EQ_STR(succ->scheduled, "2027-02-28");
        CHECK_EQ_STR(succ->repeat_anchor, "2027-01-31");
        task = giza_workspace_find_task(&ws, successor_id);
        CHECK(task != NULL);
        CHECK(giza_task_complete_with_recurrence(&ws, task,
                                                 "2027-02-28T12:00:00Z",
                                                 "2027-02-28",
                                                 successor_id) == GIZA_OK);
        succ = giza_workspace_find_task_const(&ws, successor_id);
        CHECK(succ != NULL);
        if (succ != NULL) {
            CHECK_EQ_STR(succ->scheduled, "2027-03-31");
            CHECK_EQ_STR(succ->due, "2027-04-02");
            CHECK_EQ_STR(succ->repeat_anchor, "2027-01-31");
        }
    }

    /* A recurring task with no anchor date refuses to complete. */
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-nodate", .title = "NoDate", .state = GIZA_TASK_NEXT,
        .repeat_rule = "after-done 7d"}) != NULL);
    task = giza_workspace_find_task(&ws, "t-nodate");
    CHECK(task != NULL);
    CHECK(giza_task_complete_with_recurrence(&ws, task,
                                             "2027-01-31T12:00:00Z",
                                             "2027-01-31", NULL)
          == GIZA_ERR_INVALID);
    CHECK(task->state == GIZA_TASK_NEXT);
    giza_workspace_free(&ws);
}

/* B2: a successor write that failed after the original was saved done
 * must be healable by retrying completion, without ever duplicating. */
static void test_recurrence_heal_and_reuse(void) {
    giza_workspace_t ws;
    char successor_id[32];
    giza_task_t *task;
    const giza_task_t *succ;
    size_t before;

    /* Heal: done parent, no successor; a retry weeks later spawns the
     * next cadence date after the retry date (missed Feb 28 collapses
     * into Mar 31, still on the Jan 31 anchor cadence). */
    giza_workspace_init(&ws);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-20270131-0001", .title = "Submit timesheet",
        .state = GIZA_TASK_DONE, .scheduled = "2027-01-31",
        .due = "2027-02-02", .milestone_id = "m-20270131-0001",
        .repeat_rule = "fixed 1mo", .repeat_anchor = "2027-01-31",
        .completed_at = "2027-01-31T10:00:00Z"}) != NULL);
    task = giza_workspace_find_task(&ws, "t-20270131-0001");
    CHECK(task != NULL);
    before = ws.tasks_len;
    CHECK(giza_task_complete_with_recurrence(&ws, task,
                                             "2027-03-05T09:00:00Z",
                                             "2027-03-05",
                                             successor_id) == GIZA_OK);
    CHECK(successor_id[0] != '\0');
    CHECK(ws.tasks_len == before + 1);
    succ = giza_workspace_find_task_const(&ws, successor_id);
    CHECK(succ != NULL);
    if (succ != NULL) {
        CHECK_EQ_STR(succ->scheduled, "2027-03-31");
        CHECK_EQ_STR(succ->due, "2027-04-02");
        CHECK_EQ_STR(succ->repeat_anchor, "2027-01-31");
        CHECK_EQ_STR(succ->repeat_of, "t-20270131-0001");
    }
    /* Caller saved the healed successor; a further retry is silent. */
    {
        giza_task_t *saved_succ =
            giza_workspace_find_task(&ws, successor_id);

        CHECK(saved_succ != NULL);
        saved_succ->dirty = false;
    }
    task = giza_workspace_find_task(&ws, "t-20270131-0001");
    successor_id[0] = 'x';
    CHECK(giza_task_complete_with_recurrence(&ws, task,
                                             "2027-03-06T09:00:00Z",
                                             "2027-03-06",
                                             successor_id) == GIZA_OK);
    CHECK_EQ_STR(successor_id, "");
    CHECK(ws.tasks_len == before + 1);
    giza_workspace_free(&ws);

    /* Reuse: open parent whose successor was saved first (crash before
     * the parent save) completes without spawning a second successor. */
    giza_workspace_init(&ws);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-20270131-0001", .title = "Submit timesheet",
        .state = GIZA_TASK_NEXT, .scheduled = "2027-01-31",
        .due = "2027-02-02", .milestone_id = "m-20270131-0001",
        .repeat_rule = "fixed 1mo", .repeat_anchor = "2027-01-31"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-20270131-0002", .title = "Submit timesheet",
        .state = GIZA_TASK_NEXT, .scheduled = "2027-02-28",
        .due = "2027-03-02", .milestone_id = "m-20270131-0001",
        .repeat_rule = "fixed 1mo", .repeat_anchor = "2027-01-31",
        .repeat_of = "t-20270131-0001"}) != NULL);
    task = giza_workspace_find_task(&ws, "t-20270131-0001");
    CHECK(task != NULL);
    before = ws.tasks_len;
    CHECK(giza_task_complete_with_recurrence(&ws, task,
                                             "2027-01-31T10:00:00Z",
                                             "2027-01-31",
                                             successor_id) == GIZA_OK);
    CHECK_EQ_STR(successor_id, "t-20270131-0002");
    CHECK(ws.tasks_len == before);
    task = giza_workspace_find_task(&ws, "t-20270131-0001");
    CHECK(task != NULL && task->state == GIZA_TASK_DONE);
    giza_workspace_free(&ws);

    /* Legacy: a 0.3.0 successor without repeat_of is recognized, not
     * duplicated, and gains the link for the next save. */
    giza_workspace_init(&ws);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-20270131-0001", .title = "Submit timesheet",
        .state = GIZA_TASK_DONE, .scheduled = "2027-01-31",
        .due = "2027-02-02", .milestone_id = "m-20270131-0001",
        .repeat_rule = "fixed 1mo", .repeat_anchor = "2027-01-31",
        .completed_at = "2027-01-31T10:00:00Z"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-20270131-0002", .title = "Submit timesheet",
        .state = GIZA_TASK_NEXT, .scheduled = "2027-02-28",
        .due = "2027-03-02", .milestone_id = "m-20270131-0001",
        .repeat_rule = "fixed 1mo", .repeat_anchor = "2027-01-31"}) != NULL);
    task = giza_workspace_find_task(&ws, "t-20270131-0001");
    CHECK(task != NULL);
    before = ws.tasks_len;
    CHECK(giza_task_complete_with_recurrence(&ws, task,
                                             "2027-02-01T09:00:00Z",
                                             "2027-02-01",
                                             successor_id) == GIZA_OK);
    CHECK_EQ_STR(successor_id, "t-20270131-0002");
    CHECK(ws.tasks_len == before);
    succ = giza_workspace_find_task_const(&ws, "t-20270131-0002");
    CHECK(succ != NULL);
    if (succ != NULL)
        CHECK_EQ_STR(succ->repeat_of, "t-20270131-0001");
    giza_workspace_free(&ws);
}

static void test_milestone_progress_and_check(void) {
    giza_workspace_t ws;
    giza_milestone_list_t milestones;
    giza_query_filter_t filter;
    giza_query_result_t res;
    giza_check_report_t report;
    bool saw_broken_milestone = false;

    giza_workspace_init(&ws);
    CHECK(add_project(&ws, "p-1", "ops", "Ops", -1) != NULL);
    CHECK(add_milestone_spec(&ws, "m-20270131-0001", "p-1", "Quote sent",
                             "2027-01-31", "2027-02-14",
                             GIZA_MILESTONE_OPEN) != NULL);
    CHECK(add_milestone_spec(&ws, "m-20270201-0001", "p-1", "Delivered",
                             "2027-02-01", "2027-02-01",
                             GIZA_MILESTONE_DONE) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-done-early", .title = "Draft", .state = GIZA_TASK_DONE,
        .created_at = "2027-01-10T09:00:00Z",
        .milestone_id = "m-20270131-0001"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-growth", .title = "Extra option", .state = GIZA_TASK_NEXT,
        .created_at = "2027-02-01T09:00:00Z",
        .milestone_id = "m-20270131-0001"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-cancelled", .title = "Dropped option",
        .state = GIZA_TASK_CANCELLED,
        .created_at = "2027-01-15T09:00:00Z",
        .milestone_id = "m-20270131-0001"}) != NULL);
    CHECK(add_spec(&ws, &(task_spec_t){
        .id = "t-broken", .title = "Broken link", .state = GIZA_TASK_NEXT,
        .milestone_id = "m-missing"}) != NULL);

    memset(&milestones, 0, sizeof milestones);
    CHECK(giza_query_milestones(&ws, "2027-02-20", &milestones) == GIZA_OK);
    CHECK(milestones.len == 2);
    if (milestones.len == 2) {
        /* Sorted by target date: Delivered (Feb 1) before Quote sent. */
        const giza_milestone_row_t *row = &milestones.items[1];

        CHECK_EQ_STR(milestones.items[0].milestone->id, "m-20270201-0001");
        CHECK_EQ_STR(row->milestone->id, "m-20270131-0001");
        CHECK(row->project != NULL);
        CHECK(row->total_count == 3);
        CHECK(row->open_count == 1);
        CHECK(row->done_count == 1);
        CHECK(row->cancelled_count == 1);
        CHECK(row->baseline_count == 2);
        CHECK(row->growth_count == 1);
        CHECK(row->has_slip);
        CHECK(row->slip_days == 14);
        CHECK(row->overdue);
        /* A done milestone is never overdue. */
        CHECK(!milestones.items[0].overdue);
    }
    giza_milestone_list_free(&milestones);

    /* The milestone filter selects exactly the linked tasks. */
    memset(&filter, 0, sizeof filter);
    filter.today = "2027-02-20";
    filter.stale_days = -1;
    filter.milestone_id = "m-20270131-0001";
    filter.include_closed = true;
    memset(&res, 0, sizeof res);
    CHECK(giza_query_tasks(&ws, GIZA_VIEW_ALL, &filter, &res) == GIZA_OK);
    CHECK(res.len == 3);
    giza_query_result_free(&res);

    memset(&report, 0, sizeof report);
    CHECK(giza_workspace_check(&ws, "2027-02-20", &report) == GIZA_OK);
    for (size_t i = 0; i < report.issues_len; i++) {
        if (report.issues[i].kind == GIZA_ISSUE_BROKEN_MILESTONE &&
            strcmp(report.issues[i].subject, "t-broken") == 0) {
            saw_broken_milestone = true;
        }
    }
    CHECK(saw_broken_milestone);
    giza_check_report_free(&report);
    giza_workspace_free(&ws);
}

static void test_time_tracking_and_export(void) {
    giza_workspace_t ws;
    giza_time_entry_t *entry = NULL;
    giza_time_correction_t corr;
    const giza_time_entry_t **sel = NULL;
    size_t sel_len = 0;
    char *csv = NULL;
    char *json = NULL;
    char dur[32];

    giza_workspace_init(&ws);
    CHECK(add_spec(&ws, &(task_spec_t){
                            .id = "t-20270115-0001",
                            .title = "Widget job",
                            .state = GIZA_TASK_NEXT,
                        }) != NULL);
    CHECK(add_project(&ws, "p-20270101-001", "acme", "Acme", -1) != NULL);

    /* Start, refuse a second timer, stop. */
    CHECK(giza_time_start(&ws, "t-20270115-0001", "p-20270101-001",
                          "2027-01-15T09:00:00Z", true, "setup",
                          &entry) == GIZA_OK);
    CHECK(entry != NULL);
    CHECK_EQ_STR(entry->id, "e-20270115-0001");
    CHECK(entry->revision == 1);
    CHECK(giza_time_running_const(&ws) == entry);
    CHECK(giza_time_start(&ws, NULL, NULL, "2027-01-15T09:30:00Z", false,
                          NULL, &entry) == GIZA_ERR_INVALID);
    CHECK(giza_time_start(&ws, "t-missing", NULL, "2027-01-15T09:30:00Z",
                          false, NULL, &entry) == GIZA_ERR_NOT_FOUND ||
          entry == NULL);
    CHECK(giza_time_stop(&ws, NULL, "2027-01-15T10:30:00Z", &entry) ==
          GIZA_OK);
    CHECK(giza_time_entry_seconds(entry, NULL) == 5400);
    giza_time_format_duration(5400, dur, sizeof dur);
    CHECK_EQ_STR(dur, "1h30min");
    CHECK(giza_time_stop(&ws, "e-20270115-0001", "2027-01-15T11:00:00Z",
                         &entry) == GIZA_ERR_INVALID);

    /* Manual entry with identical start/end is a valid zero block. */
    CHECK(giza_time_add(&ws, NULL, NULL, "2027-01-15T09:00:00Z",
                        "2027-01-15T09:00:00Z", false, NULL, &entry) ==
          GIZA_OK);
    CHECK_EQ_STR(entry->id, "e-20270115-0002");
    CHECK(giza_time_entry_seconds(entry, NULL) == 0);

    /* Correction bumps revision; end before start is refused whole. */
    memset(&corr, 0, sizeof corr);
    corr.billable = -1;
    corr.end = "2027-01-15T08:00:00Z";
    CHECK(giza_time_correct(&ws, "e-20270115-0001", &corr) ==
          GIZA_ERR_INVALID);
    {
        const giza_time_entry_t *found =
            giza_workspace_find_time_entry_const(&ws, "e-20270115-0001");
        CHECK(found != NULL && found->revision == 1);
    }
    corr.end = "2027-01-15T11:00:00Z";
    corr.billable = 0;
    corr.note = "setup, revised";
    CHECK(giza_time_correct(&ws, "e-20270115-0001", &corr) == GIZA_OK);
    {
        const giza_time_entry_t *found =
            giza_workspace_find_time_entry_const(&ws, "e-20270115-0001");
        CHECK(found != NULL);
        CHECK(found->revision == 2);
        CHECK(!found->billable);
        CHECK(giza_time_entry_seconds(found, NULL) == 7200);
    }

    /* Export selection excludes running entries and honors dates. */
    CHECK(giza_time_start(&ws, NULL, NULL, "2027-01-16T09:00:00Z", false,
                          NULL, &entry) == GIZA_OK);
    CHECK(giza_time_export_select(&ws, NULL, NULL, &sel, &sel_len) ==
          GIZA_OK);
    CHECK(sel_len == 2);
    giza_time_export_selection_free(sel);
    sel = NULL;
    CHECK(giza_time_export_select(&ws, "2027-01-16", NULL, &sel, &sel_len) ==
          GIZA_OK);
    CHECK(sel_len == 0);
    giza_time_export_selection_free(sel);
    sel = NULL;
    CHECK(giza_time_stop(&ws, NULL, "2027-01-16T09:15:00Z", &entry) ==
          GIZA_OK);

    /* CSV and JSON carry the contract columns and receipt. */
    CHECK(giza_time_export_select(&ws, NULL, NULL, &sel, &sel_len) ==
          GIZA_OK);
    CHECK(giza_time_export_csv(sel, sel_len, "2027-01-17T12:00:00Z",
                               &csv) == GIZA_OK);
    CHECK(strstr(csv,
                 "id,task_id,project_id,start,end,billable,"
                 "duration_seconds,revision,exported_at,note\n") != NULL);
    CHECK(strstr(csv, "2027-01-15T11:00:00Z,false,7200,2,"
                      "2027-01-17T12:00:00Z,\"setup, revised\"") != NULL);
    CHECK(giza_time_export_json(sel, sel_len, "2027-01-17T12:00:00Z",
                                &json) == GIZA_OK);
    CHECK(strstr(json, "\"contract\": 1") != NULL);
    CHECK(strstr(json, "\"duration_seconds\": 7200") != NULL);
    CHECK(strstr(json, "\"revision\": 2") != NULL);
    free(csv);
    free(json);
    csv = NULL;
    json = NULL;

    /* A correction that moves the start across a month registers the
     * new month dirty and re-exports at a higher revision. */
    memset(&corr, 0, sizeof corr);
    corr.billable = -1;
    corr.start = "2027-02-01T09:00:00Z";
    corr.end = "2027-02-01T10:00:00Z";
    CHECK(giza_time_correct(&ws, "e-20270115-0001", &corr) == GIZA_OK);
    {
        const giza_time_entry_t *found =
            giza_workspace_find_time_entry_const(&ws, "e-20270115-0001");
        bool saw_feb = false;
        size_t i;

        CHECK(found != NULL && found->revision == 3);
        for (i = 0; i < ws.time_months_len; i++) {
            if (strcmp(ws.time_months[i].month, "2027-02") == 0 &&
                ws.time_months[i].dirty) {
                saw_feb = true;
            }
        }
        CHECK(saw_feb);
    }
    giza_time_export_selection_free(sel);
    sel = NULL;
    CHECK(giza_time_export_select(&ws, "2027-02-01", "2027-02-28", &sel,
                                  &sel_len) == GIZA_OK);
    CHECK(sel_len == 1);
    CHECK(giza_time_export_csv(sel, sel_len, "2027-02-02T12:00:00Z",
                               &csv) == GIZA_OK);
    CHECK(strstr(csv, "e-20270115-0001,t-20270115-0001,p-20270101-001,"
                      "2027-02-01T09:00:00Z,2027-02-01T10:00:00Z,false,"
                      "3600,3,") != NULL);
    free(csv);
    giza_time_export_selection_free(sel);

    /* Duration formatting edges. */
    giza_time_format_duration(45, dur, sizeof dur);
    CHECK_EQ_STR(dur, "45s");
    giza_time_format_duration(720, dur, sizeof dur);
    CHECK_EQ_STR(dur, "12min");
    giza_time_format_duration(-5, dur, sizeof dur);
    CHECK_EQ_STR(dur, "0s");

    giza_workspace_free(&ws);
}

int main(void) {
    test_open_and_next_id();
    test_waiting_reasons();
    test_blocking_resolution();
    test_views_and_midnight();
    test_stale_and_aging();
    test_search_and_filters();
    test_projects_and_wip();
    test_workspace_check();
    test_deterministic_ordering();
    test_recurrence_next();
    test_recurrence_spawn();
    test_recurrence_heal_and_reuse();
    test_milestone_progress_and_check();
    test_time_tracking_and_export();

    if (g_failures > 0) {
        fprintf(stderr, "%d query test failure(s)\n", g_failures);
        return 1;
    }
    printf("query tests: all passed\n");
    return 0;
}
