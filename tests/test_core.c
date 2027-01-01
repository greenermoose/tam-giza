#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <tam.h>

#include "giza_format.h"
#include "giza_model.h"
#include "giza_store.h"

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

static bool make_temp_dir(char out[64]) {
    snprintf(out, 64, "/tmp/tam-giza-test-XXXXXX");
    return mkdtemp(out) != NULL;
}

static void remove_dir_recursive(const char *path) {
    if (path == NULL || path[0] == '\0') {
        return;
    }
    (void)tam_fs_remove_tree(AT_FDCWD, path);
}

static bool write_raw_file(const char *path, const char *content) {
    return tam_fs_write_atomic(path, content, strlen(content), 0, 0644) >= 0;
}

static void test_date_and_id_validation(void) {
    char now[21];

    CHECK(giza_valid_key("title", 5));
    CHECK(giza_valid_key("wait_until", 10));
    CHECK(giza_valid_key("x_custom_2", 10));
    CHECK(!giza_valid_key("", 0));
    CHECK(!giza_valid_key("Title", 5));
    CHECK(!giza_valid_key("1abc", 4));
    CHECK(!giza_valid_key("a-b", 3));

    CHECK(giza_valid_slug("harbor-roasters"));
    CHECK(giza_valid_slug("proj-2026"));
    CHECK(!giza_valid_slug(""));
    CHECK(!giza_valid_slug("BadSlug"));
    CHECK(!giza_valid_slug("../escape"));

    CHECK(giza_valid_id("t-20261230-0001"));
    CHECK(giza_valid_id("p_20261230_001"));
    CHECK(!giza_valid_id(""));
    CHECK(!giza_valid_id("bad/id"));

    CHECK(giza_valid_date("2026-12-30"));
    CHECK(giza_valid_date("2024-02-29"));
    CHECK(giza_valid_date("2000-02-29"));
    CHECK(!giza_valid_date("2026-02-29"));
    CHECK(!giza_valid_date("1900-02-29"));
    CHECK(!giza_valid_date("2026-13-01"));
    CHECK(!giza_valid_date("2026-04-31"));
    CHECK(!giza_valid_date("2026-12-3"));

    CHECK(giza_valid_timestamp("2026-12-30T15:42:00Z"));
    CHECK(!giza_valid_timestamp("2026-12-30T24:00:00Z"));
    CHECK(!giza_valid_timestamp("2026-12-30 15:42:00Z"));
    CHECK(!giza_valid_timestamp("2026-12-30T15:42:00"));

    CHECK(giza_now_utc(now) == GIZA_OK);
    CHECK(giza_valid_timestamp(now));
}

static void test_task_roundtrip_and_unknown_fields(void) {
    const char *raw =
        "# comment line in header\n"
        "format: 1\n"
        "id: t-20261230-0001\n"
        "title: Send revised quote to Harbor Roasters\n"
        "state: waiting\n"
        "project: p-20261230-001\n"
        "priority: high\n"
        "scheduled: 2026-12-30\n"
        "due: 2027-01-05\n"
        "wait_until: 2027-01-02\n"
        "waiting_on: Sam to confirm delivery dates\n"
        "blocked_by: t-20261230-0002, t-20261230-0003\n"
        "tags: quote, client\n"
        "resume_note: Draft is in quotes/harbor-v2.md\n"
        "assignee: alex\n"
        "milestone: m-202701-001\n"
        "repeat: fixed 1mo\n"
        "repeat_anchor: 2026-12-31\n"
        "repeat_of: t-20261229-0007\n"
        "visibility: client\n"
        "billable: true\n"
        "created_at: 2026-12-30T14:10:00Z\n"
        "updated_at: 2026-12-30T15:42:00Z\n"
        "x_first_custom: alpha value\n"
        "x_second_custom: beta: with colon\n"
        "---\n"
        "Spoke with Sam on Tuesday.   \n"
        "---\n"
        "- standard 3-week schedule\n"
        "- expedited 10-day schedule\n";

    giza_task_t task;
    giza_task_t reloaded;
    giza_parse_err_t perr;
    char *formatted = NULL;
    size_t formatted_len = 0;

    giza_task_init(&task);
    CHECK(giza_parse_task(raw, strlen(raw), &task, &perr) == GIZA_OK);
    CHECK_EQ_STR(task.id, "t-20261230-0001");
    CHECK_EQ_STR(task.title, "Send revised quote to Harbor Roasters");
    CHECK(task.state == GIZA_TASK_WAITING);
    CHECK_EQ_STR(task.project_id, "p-20261230-001");
    CHECK(task.priority == GIZA_PRIORITY_HIGH);
    CHECK_EQ_STR(task.scheduled, "2026-12-30");
    CHECK_EQ_STR(task.due, "2027-01-05");
    CHECK_EQ_STR(task.wait_until, "2027-01-02");
    CHECK_EQ_STR(task.waiting_on, "Sam to confirm delivery dates");
    CHECK(task.blocked_by.len == 2);
    CHECK_EQ_STR(task.blocked_by.items[0], "t-20261230-0002");
    CHECK_EQ_STR(task.blocked_by.items[1], "t-20261230-0003");
    CHECK(task.tags.len == 2);
    CHECK_EQ_STR(task.tags.items[0], "quote");
    CHECK_EQ_STR(task.tags.items[1], "client");
    CHECK_EQ_STR(task.assignee, "alex");
    CHECK_EQ_STR(task.milestone_id, "m-202701-001");
    CHECK(task.repeat.mode == GIZA_REPEAT_FIXED);
    CHECK(task.repeat.count == 1);
    CHECK(task.repeat.unit == 'm');
    CHECK_EQ_STR(task.repeat_anchor, "2026-12-31");
    CHECK_EQ_STR(task.repeat_of, "t-20261229-0007");
    CHECK(task.visibility == GIZA_VISIBILITY_CLIENT);
    CHECK(task.billable);
    CHECK(task.unknown_fields.len == 2);
    CHECK_EQ_STR(task.unknown_fields.items[0].key, "x_first_custom");
    CHECK_EQ_STR(task.unknown_fields.items[0].value, "alpha value");
    CHECK_EQ_STR(task.unknown_fields.items[1].key, "x_second_custom");
    CHECK_EQ_STR(task.unknown_fields.items[1].value, "beta: with colon");

    /* Structured edit should preserve unknown fields and exact body. */
    CHECK(giza_task_set_state(&task, GIZA_TASK_DONE,
                              "2026-12-30T18:00:00Z") == GIZA_OK);
    CHECK_EQ_STR(task.completed_at, "2026-12-30T18:00:00Z");

    CHECK(giza_format_task(&task, &formatted, &formatted_len) == GIZA_OK);
    CHECK(strstr(formatted, "repeat: fixed 1mo\n") != NULL);
    CHECK(strstr(formatted, "repeat_anchor: 2026-12-31\n") != NULL);
    CHECK(strstr(formatted, "repeat_of: t-20261229-0007\n") != NULL);
    giza_task_init(&reloaded);
    CHECK(giza_parse_task(formatted, formatted_len, &reloaded, &perr) == GIZA_OK);

    CHECK(reloaded.repeat.mode == GIZA_REPEAT_FIXED);
    CHECK(reloaded.repeat.count == 1);
    CHECK(reloaded.repeat.unit == 'm');
    CHECK_EQ_STR(reloaded.repeat_anchor, "2026-12-31");
    CHECK_EQ_STR(reloaded.repeat_of, "t-20261229-0007");
    CHECK(reloaded.state == GIZA_TASK_DONE);
    CHECK_EQ_STR(reloaded.completed_at, "2026-12-30T18:00:00Z");
    CHECK(reloaded.unknown_fields.len == 2);
    CHECK_EQ_STR(reloaded.unknown_fields.items[0].key, "x_first_custom");
    CHECK_EQ_STR(reloaded.unknown_fields.items[0].value, "alpha value");
    CHECK_EQ_STR(reloaded.unknown_fields.items[1].key, "x_second_custom");
    CHECK_EQ_STR(reloaded.unknown_fields.items[1].value, "beta: with colon");
    CHECK(reloaded.body_len == task.body_len);
    CHECK_EQ_STR(reloaded.body,
                 "Spoke with Sam on Tuesday.   \n"
                 "---\n"
                 "- standard 3-week schedule\n"
                 "- expedited 10-day schedule\n");

    free(formatted);
    giza_task_free(&task);
    giza_task_free(&reloaded);
}

static void test_project_and_config_roundtrip(void) {
    const char *conf_raw =
        "format: 1\n"
        "default_wip_limit: 5\n"
        "stale_days: 21\n"
        "x_theme_hint: warm\n";
    const char *proj_raw =
        "format: 1\n"
        "id: p-20261230-001\n"
        "slug: harbor-roasters\n"
        "name: Harbor Roasters\n"
        "status: paused\n"
        "client: Harbor Roasters LLC\n"
        "wip_limit: 2\n"
        "created_at: 2026-12-30T10:00:00Z\n"
        "updated_at: 2026-12-30T11:00:00Z\n"
        "x_account_code: HR-042\n"
        "---\n"
        "Notes about Harbor.\n";

    giza_workspace_t ws;
    giza_workspace_t ws2;
    giza_project_t proj;
    giza_project_t proj2;
    giza_parse_err_t perr;
    char *buf = NULL;
    size_t len = 0;

    giza_workspace_init(&ws);
    CHECK(giza_parse_config(conf_raw, strlen(conf_raw), &ws, &perr) == GIZA_OK);
    CHECK(ws.default_wip_limit == 5);
    CHECK(ws.stale_days == 21);
    CHECK(ws.config_unknown_fields.len == 1);
    CHECK_EQ_STR(ws.config_unknown_fields.items[0].key, "x_theme_hint");
    CHECK_EQ_STR(ws.config_unknown_fields.items[0].value, "warm");

    CHECK(giza_format_config(&ws, &buf, &len) == GIZA_OK);
    giza_workspace_init(&ws2);
    CHECK(giza_parse_config(buf, len, &ws2, &perr) == GIZA_OK);
    CHECK(ws2.default_wip_limit == 5);
    CHECK(ws2.stale_days == 21);
    CHECK(ws2.config_unknown_fields.len == 1);
    CHECK_EQ_STR(ws2.config_unknown_fields.items[0].value, "warm");
    free(buf);
    buf = NULL;

    giza_project_init(&proj);
    CHECK(giza_parse_project(proj_raw, strlen(proj_raw), &proj, &perr) == GIZA_OK);
    CHECK(proj.status == GIZA_PROJECT_PAUSED);
    CHECK(proj.wip_limit == 2);
    CHECK(proj.unknown_fields.len == 1);
    CHECK_EQ_STR(proj.unknown_fields.items[0].key, "x_account_code");
    CHECK_EQ_STR(proj.notes, "Notes about Harbor.\n");

    CHECK(giza_format_project(&proj, &buf, &len) == GIZA_OK);
    giza_project_init(&proj2);
    CHECK(giza_parse_project(buf, len, &proj2, &perr) == GIZA_OK);
    CHECK_EQ_STR(proj2.client, "Harbor Roasters LLC");
    CHECK(proj2.wip_limit == 2);
    CHECK(proj2.unknown_fields.len == 1);
    CHECK_EQ_STR(proj2.unknown_fields.items[0].value, "HR-042");
    CHECK_EQ_STR(proj2.notes, "Notes about Harbor.\n");

    free(buf);
    giza_project_free(&proj);
    giza_project_free(&proj2);
    giza_workspace_free(&ws);
    giza_workspace_free(&ws2);
}

static void test_higher_format_version_readonly(void) {
    const char *future_task =
        "format: 2\n"
        "id: t-20261230-0099\n"
        "title: Future schema task\n"
        "state: next\n"
        "created_at: 2026-12-30T14:10:00Z\n"
        "updated_at: 2026-12-30T14:10:00Z\n"
        "---\n"
        "Body.\n";
    giza_task_t task;
    giza_parse_err_t perr;
    char *out = NULL;
    size_t out_len = 0;

    giza_task_init(&task);
    CHECK(giza_parse_task(future_task, strlen(future_task), &task, &perr) == GIZA_OK);
    CHECK(task.format_version == 2);
    CHECK(task.read_only);
    CHECK(giza_format_task(&task, &out, &out_len) == GIZA_ERR_UNSUPPORTED_FORMAT);
    CHECK(out == NULL);

    giza_task_free(&task);
}

static giza_task_t *make_test_task(giza_workspace_t *ws, const char *id,
                                   const char *title) {
    giza_task_t t;
    giza_task_t *added = NULL;

    giza_task_init(&t);
    if (giza_set_str(&t.id, id) != GIZA_OK ||
        giza_set_str(&t.title, title) != GIZA_OK ||
        giza_set_str(&t.created_at, "2026-12-30T12:00:00Z") != GIZA_OK ||
        giza_set_str(&t.updated_at, "2026-12-30T12:00:00Z") != GIZA_OK) {
        giza_task_free(&t);
        return NULL;
    }
    if (giza_workspace_add_task(ws, &t, &added) != GIZA_OK) {
        giza_task_free(&t);
        return NULL;
    }
    return added;
}

static void test_blocked_by_cycles(void) {
    giza_workspace_t ws;
    giza_task_t *a;
    giza_task_t *b;
    giza_task_t *c;
    giza_task_t *d;
    const char *cycle_id = NULL;

    giza_workspace_init(&ws);
    CHECK(make_test_task(&ws, "t-a", "Task A") != NULL);
    CHECK(make_test_task(&ws, "t-b", "Task B") != NULL);
    CHECK(make_test_task(&ws, "t-c", "Task C") != NULL);
    CHECK(make_test_task(&ws, "t-d", "Task D") != NULL);

    a = giza_workspace_find_task(&ws, "t-a");
    b = giza_workspace_find_task(&ws, "t-b");
    c = giza_workspace_find_task(&ws, "t-c");
    d = giza_workspace_find_task(&ws, "t-d");
    CHECK(a != NULL && b != NULL && c != NULL && d != NULL);

    /* Self-cycle rejected. */
    CHECK(giza_task_add_blocked_by(&ws, a, "t-a") == GIZA_ERR_CYCLE);

    /* Diamond DAG allowed: A -> B, A -> C, B -> D, C -> D. */
    CHECK(giza_task_add_blocked_by(&ws, a, "t-b") == GIZA_OK);
    CHECK(giza_task_add_blocked_by(&ws, a, "t-c") == GIZA_OK);
    CHECK(giza_task_add_blocked_by(&ws, b, "t-d") == GIZA_OK);
    CHECK(giza_task_add_blocked_by(&ws, c, "t-d") == GIZA_OK);
    CHECK(!giza_workspace_detect_cycles(&ws, &cycle_id));

    /* 2-cycle rejected: B -> A. */
    CHECK(giza_task_add_blocked_by(&ws, b, "t-a") == GIZA_ERR_CYCLE);
    /* 3-cycle rejected: D -> A. */
    CHECK(giza_task_add_blocked_by(&ws, d, "t-a") == GIZA_ERR_CYCLE);

    /* Simulate externally hand-edited cycle: push D -> A directly. */
    CHECK(giza_str_list_push(&d->blocked_by, "t-a", 3) == GIZA_OK);
    CHECK(giza_workspace_detect_cycles(&ws, &cycle_id));
    CHECK(cycle_id != NULL);

    giza_workspace_free(&ws);
}

static void test_atomic_save_and_stray_tmp(void) {
    char dir[64];
    giza_workspace_t ws;
    giza_workspace_t loaded;
    giza_task_t *t;
    giza_parse_err_t perr;
    char *stray1 = NULL;
    char *stray2 = NULL;

    CHECK(make_temp_dir(dir));
    CHECK(giza_workspace_create(dir, &ws) == GIZA_OK);

    t = make_test_task(&ws, "t-20261230-0001", "Verify atomic write");
    CHECK(t != NULL);
    CHECK(giza_save_task(&ws, t, false) == GIZA_OK);
    CHECK(t->disk_hash != 0);
    CHECK(!t->dirty);

    /* Simulate interrupted saves left behind as *.tmp.* files. */
    stray1 = tam_path_join(dir, "giza.conf.tmp.9999");
    stray2 = tam_path_join(dir, "tasks/t-20261230-0001.md.tmp.12345");
    CHECK(stray1 != NULL && stray2 != NULL);
    CHECK(write_raw_file(stray1, "format: 1\ndefault_wip_limit: 99\n"));
    CHECK(write_raw_file(stray2, "half written garbage"));

    CHECK(giza_workspace_load(dir, &loaded, &perr) == GIZA_OK);
    CHECK(loaded.tasks_len == 1);
    CHECK_EQ_STR(loaded.tasks[0].title, "Verify atomic write");
    CHECK(loaded.default_wip_limit == GIZA_DEFAULT_WIP_LIMIT);
    CHECK(loaded.stray_tmps.len == 2);
    CHECK_EQ_STR(loaded.stray_tmps.items[0], "giza.conf.tmp.9999");
    CHECK_EQ_STR(loaded.stray_tmps.items[1], "tasks/t-20261230-0001.md.tmp.12345");
    /* Stray files must not be silently deleted on load. */
    CHECK(tam_fs_file_exists(stray1));
    CHECK(tam_fs_file_exists(stray2));

    free(stray1);
    free(stray2);
    giza_workspace_free(&ws);
    giza_workspace_free(&loaded);
    remove_dir_recursive(dir);
}

static void test_conflict_detection_and_resolution(void) {
    char dir[64];
    giza_workspace_t ws;
    giza_workspace_t loaded;
    giza_task_t *t;
    giza_parse_err_t perr;
    char *conflict_copy = NULL;
    char *disk_content = NULL;
    size_t disk_len = 0;

    CHECK(make_temp_dir(dir));
    CHECK(giza_workspace_create(dir, &ws) == GIZA_OK);

    t = make_test_task(&ws, "t-20261230-0010", "Original title");
    CHECK(t != NULL);
    CHECK(giza_save_task(&ws, t, false) == GIZA_OK);
    giza_workspace_free(&ws);

    /* Load workspace, then edit file on disk externally. */
    CHECK(giza_workspace_load(dir, &loaded, &perr) == GIZA_OK);
    CHECK(loaded.tasks_len == 1);
    t = &loaded.tasks[0];

    CHECK(write_raw_file(
        t->file_path,
        "format: 1\n"
        "id: t-20261230-0010\n"
        "title: External editor title\n"
        "state: next\n"
        "created_at: 2026-12-30T12:00:00Z\n"
        "updated_at: 2026-12-30T13:00:00Z\n"
        "---\n"
        "Edited outside tam-giza.\n"));

    /* Local edit attempt must detect conflict and refuse overwrite. */
    CHECK(giza_set_str(&t->title, "Local in-memory title") == GIZA_OK);
    t->dirty = true;
    CHECK(giza_save_task(&loaded, t, false) == GIZA_ERR_CONFLICT);
    CHECK(t->conflicted);
    CHECK(loaded.conflicts == 1);

    /* Confirm on-disk file was NOT overwritten. */
    disk_content = tam_fs_read(t->file_path, 65536, &disk_len);
    CHECK(disk_content != NULL);
    CHECK(strstr(disk_content, "External editor title") != NULL);
    free(disk_content);

    /* Resolution option 1: save a conflict copy without touching original. */
    CHECK(giza_task_save_conflict_copy(&loaded, t, &conflict_copy) == GIZA_OK);
    CHECK(conflict_copy != NULL && tam_fs_file_exists(conflict_copy));
    disk_content = tam_fs_read(conflict_copy, 65536, &disk_len);
    CHECK(disk_content != NULL);
    CHECK(strstr(disk_content, "Local in-memory title") != NULL);
    free(disk_content);
    char *second = NULL;
    CHECK(giza_task_save_conflict_copy(&loaded, t, &second) == GIZA_OK);
    CHECK(second && conflict_copy && strcmp(second, conflict_copy) != 0);
    free(second);
    free(conflict_copy);

    /* The sidecar must not break the next full load as a duplicate. */
    {
        giza_workspace_t again;
        giza_workspace_init(&again);
        CHECK(giza_workspace_load(dir, &again, &perr) == GIZA_OK);
        CHECK(again.tasks_len == 1);
        giza_workspace_free(&again);
    }

    /* Resolution option 2: reload from disk. */
    CHECK(giza_task_reload(&loaded, t, &perr) == GIZA_OK);
    CHECK(!t->conflicted);
    CHECK(loaded.conflicts == 0);
    CHECK_EQ_STR(t->title, "External editor title");
    CHECK_EQ_STR(t->body, "Edited outside tam-giza.\n");

    /* Resolution option 3: force save (keep local) after another external edit. */
    CHECK(write_raw_file(
        t->file_path,
        "format: 1\n"
        "id: t-20261230-0010\n"
        "title: Second external edit\n"
        "state: next\n"
        "created_at: 2026-12-30T12:00:00Z\n"
        "updated_at: 2026-12-30T13:05:00Z\n"
        "---\n"));
    CHECK(giza_set_str(&t->title, "Chosen local title") == GIZA_OK);
    CHECK(giza_save_task(&loaded, t, false) == GIZA_ERR_CONFLICT);
    CHECK(giza_save_task(&loaded, t, true) == GIZA_OK);
    CHECK(!t->conflicted);
    CHECK(loaded.conflicts == 0);

    /* External deletion must also surface as a conflict. */
    CHECK(unlink(t->file_path) == 0);
    CHECK(giza_save_task(&loaded, t, false) == GIZA_ERR_CONFLICT);

    giza_workspace_free(&loaded);
    remove_dir_recursive(dir);
}

static bool copy_file_simple(const char *src, const char *dst) {
    size_t len = 0;
    char *buf = tam_fs_read(src, 4u * 1024u * 1024u, &len);
    bool ok;

    if (buf == NULL) {
        return false;
    }
    ok = tam_fs_write_atomic(dst, buf, len, 0, 0644) >= 0;
    free(buf);
    return ok;
}

static void test_clean_workspace_restore(void) {
    char src_dir[64];
    char dst_dir[64];
    giza_workspace_t ws;
    giza_workspace_t restored;
    giza_project_t proj;
    giza_project_t *p = NULL;
    giza_task_t *t1;
    giza_task_t *t2;
    giza_parse_err_t perr;
    char *dst_projects = NULL;
    char *dst_tasks = NULL;
    char *s = NULL;
    char *d = NULL;

    CHECK(make_temp_dir(src_dir));
    CHECK(make_temp_dir(dst_dir));

    CHECK(giza_workspace_create(src_dir, &ws) == GIZA_OK);
    giza_project_init(&proj);
    CHECK(giza_set_str(&proj.id, "p-20261230-001") == GIZA_OK);
    CHECK(giza_set_str(&proj.slug, "harbor") == GIZA_OK);
    CHECK(giza_set_str(&proj.name, "Harbor Refresh") == GIZA_OK);
    CHECK(giza_set_str(&proj.client, "Harbor Roasters") == GIZA_OK);
    CHECK(giza_set_str(&proj.created_at, "2026-12-30T10:00:00Z") == GIZA_OK);
    CHECK(giza_set_str(&proj.updated_at, "2026-12-30T10:00:00Z") == GIZA_OK);
    CHECK(giza_set_str_len(&proj.notes, &proj.notes_len,
                           "Project body.\n", 14) == GIZA_OK);
    CHECK(giza_workspace_add_project(&ws, &proj, &p) == GIZA_OK);
    p->dirty = true;

    t1 = make_test_task(&ws, "t-20261230-0001", "Confirm dates");
    t2 = make_test_task(&ws, "t-20261230-0002", "Send revised quote");
    CHECK(t1 != NULL && t2 != NULL);
    t1 = giza_workspace_find_task(&ws, "t-20261230-0001");
    t2 = giza_workspace_find_task(&ws, "t-20261230-0002");
    CHECK(giza_set_str(&t2->project_id, "p-20261230-001") == GIZA_OK);
    CHECK(giza_task_add_blocked_by(&ws, t2, "t-20261230-0001") == GIZA_OK);
    CHECK(giza_str_list_push(&t2->tags, "quote", 5) == GIZA_OK);
    CHECK(giza_kv_list_push(&t2->unknown_fields, "x_keep", 6, "yes", 3) == GIZA_OK);
    CHECK(giza_set_str_len(&t2->body, &t2->body_len, "Quote details.\n", 15) == GIZA_OK);

    CHECK(giza_workspace_save(&ws) == GIZA_OK);

    /* Copy only the plain-text workspace files to a fresh directory. */
    dst_projects = tam_path_join(dst_dir, "projects");
    dst_tasks = tam_path_join(dst_dir, "tasks");
    CHECK(dst_projects != NULL && dst_tasks != NULL);
    CHECK(tam_fs_mkdir_p(dst_projects, 0755));
    CHECK(tam_fs_mkdir_p(dst_tasks, 0755));

    s = tam_path_join(src_dir, "giza.conf");
    d = tam_path_join(dst_dir, "giza.conf");
    CHECK(copy_file_simple(s, d));
    free(s);
    free(d);

    s = tam_path_join(src_dir, "projects/harbor.md");
    d = tam_path_join(dst_dir, "projects/harbor.md");
    CHECK(copy_file_simple(s, d));
    free(s);
    free(d);

    s = tam_path_join(src_dir, "tasks/t-20261230-0001.md");
    d = tam_path_join(dst_dir, "tasks/t-20261230-0001.md");
    CHECK(copy_file_simple(s, d));
    free(s);
    free(d);

    s = tam_path_join(src_dir, "tasks/t-20261230-0002.md");
    d = tam_path_join(dst_dir, "tasks/t-20261230-0002.md");
    CHECK(copy_file_simple(s, d));
    free(s);
    free(d);

    /* Load from the fresh copy and verify full fidelity. */
    CHECK(giza_workspace_load(dst_dir, &restored, &perr) == GIZA_OK);
    CHECK(restored.projects_len == 1);
    CHECK(restored.tasks_len == 2);
    CHECK_EQ_STR(restored.projects[0].id, "p-20261230-001");
    CHECK_EQ_STR(restored.projects[0].notes, "Project body.\n");

    t2 = giza_workspace_find_task(&restored, "t-20261230-0002");
    CHECK(t2 != NULL);
    CHECK_EQ_STR(t2->project_id, "p-20261230-001");
    CHECK(t2->blocked_by.len == 1);
    CHECK_EQ_STR(t2->blocked_by.items[0], "t-20261230-0001");
    CHECK(t2->tags.len == 1);
    CHECK_EQ_STR(t2->tags.items[0], "quote");
    CHECK(t2->unknown_fields.len == 1);
    CHECK_EQ_STR(t2->unknown_fields.items[0].key, "x_keep");
    CHECK_EQ_STR(t2->unknown_fields.items[0].value, "yes");
    CHECK_EQ_STR(t2->body, "Quote details.\n");

    free(dst_projects);
    free(dst_tasks);
    giza_workspace_free(&ws);
    giza_workspace_free(&restored);
    remove_dir_recursive(src_dir);
    remove_dir_recursive(dst_dir);
}

static void test_repeat_rule_parsing(void) {
    giza_repeat_t r;
    char buf[32];

    CHECK(giza_repeat_from_str("fixed 1mo", &r));
    CHECK(r.mode == GIZA_REPEAT_FIXED && r.count == 1 && r.unit == 'm');
    CHECK(giza_repeat_from_str("after-done 7d", &r));
    CHECK(r.mode == GIZA_REPEAT_AFTER_DONE && r.count == 7 && r.unit == 'd');
    CHECK(giza_repeat_from_str("fixed 2w", &r));
    CHECK(r.mode == GIZA_REPEAT_FIXED && r.count == 2 && r.unit == 'w');
    CHECK(giza_repeat_to_str(&r, buf, sizeof buf) >= 0);
    CHECK_EQ_STR(buf, "fixed 2w");

    CHECK(!giza_repeat_from_str("weekly", &r));
    CHECK(!giza_repeat_from_str("fixed 0d", &r));
    CHECK(!giza_repeat_from_str("fixed -1d", &r));
    CHECK(!giza_repeat_from_str("fixed 1y", &r));
    CHECK(!giza_repeat_from_str("fixed1mo", &r));
    CHECK(!giza_repeat_from_str("fixed 1mo ", &r));
    CHECK(!giza_repeat_from_str("", &r));
    CHECK(!giza_repeat_from_str(NULL, &r));

    /* A bad repeat header is a parse error, not an unknown field. */
    {
        const char *raw =
            "format: 1\nid: t-x\ntitle: X\nstate: next\n"
            "repeat: whenever\n"
            "created_at: 2026-12-30T00:00:00Z\n"
            "updated_at: 2026-12-30T00:00:00Z\n---\n";
        giza_task_t task;
        giza_parse_err_t perr;

        giza_task_init(&task);
        CHECK(giza_parse_task(raw, strlen(raw), &task, &perr)
              == GIZA_ERR_PARSE);
        giza_task_free(&task);
    }

    /* Invalid repeat_anchor / repeat_of headers are parse errors too. */
    {
        const char *raws[] = {
            "format: 1\nid: t-x\ntitle: X\nstate: next\n"
            "repeat: fixed 1mo\nrepeat_anchor: 2027-02-30\n"
            "created_at: 2026-12-30T00:00:00Z\n"
            "updated_at: 2026-12-30T00:00:00Z\n---\n",
            "format: 1\nid: t-x\ntitle: X\nstate: next\n"
            "repeat: fixed 1mo\nrepeat_of: not an id!\n"
            "created_at: 2026-12-30T00:00:00Z\n"
            "updated_at: 2026-12-30T00:00:00Z\n---\n",
        };

        for (size_t i = 0; i < sizeof raws / sizeof raws[0]; i++) {
            giza_task_t task;
            giza_parse_err_t perr;

            giza_task_init(&task);
            CHECK(giza_parse_task(raws[i], strlen(raws[i]), &task, &perr)
                  == GIZA_ERR_PARSE);
            giza_task_free(&task);
        }
    }
}

static void test_milestone_roundtrip_and_validation(void) {
    const char *raw =
        "format: 1\n"
        "id: m-20270131-001\n"
        "project: p-20261230-001\n"
        "name: Quote sent\n"
        "baseline_date: 2027-01-31\n"
        "target_date: 2027-02-14\n"
        "condition: Client confirms the revised quote in writing\n"
        "status: open\n"
        "visibility: client\n"
        "x_custom_keep: yes\n"
        "---\n"
        "Sent the standard option first.\n";
    giza_milestone_t ms;
    giza_milestone_t reloaded;
    giza_parse_err_t perr;
    char *formatted = NULL;
    size_t formatted_len = 0;

    giza_milestone_init(&ms);
    CHECK(giza_parse_milestone(raw, strlen(raw), &ms, &perr) == GIZA_OK);
    CHECK_EQ_STR(ms.id, "m-20270131-001");
    CHECK_EQ_STR(ms.project_id, "p-20261230-001");
    CHECK_EQ_STR(ms.name, "Quote sent");
    CHECK_EQ_STR(ms.baseline_date, "2027-01-31");
    CHECK_EQ_STR(ms.target_date, "2027-02-14");
    CHECK_EQ_STR(ms.condition, "Client confirms the revised quote in writing");
    CHECK(ms.status == GIZA_MILESTONE_OPEN);
    CHECK(ms.visibility == GIZA_VISIBILITY_CLIENT);
    CHECK(ms.unknown_fields.len == 1);
    CHECK_EQ_STR(ms.unknown_fields.items[0].key, "x_custom_keep");
    CHECK_EQ_STR(ms.notes, "Sent the standard option first.\n");

    CHECK(giza_format_milestone(&ms, &formatted, &formatted_len) == GIZA_OK);
    giza_milestone_init(&reloaded);
    CHECK(giza_parse_milestone(formatted, formatted_len, &reloaded, &perr)
          == GIZA_OK);
    CHECK_EQ_STR(reloaded.name, "Quote sent");
    CHECK_EQ_STR(reloaded.baseline_date, "2027-01-31");
    CHECK_EQ_STR(reloaded.unknown_fields.items[0].value, "yes");
    free(formatted);
    giza_milestone_free(&ms);
    giza_milestone_free(&reloaded);

    /* Invalid status, invalid date, and missing name all fail. */
    const char *bad_status =
        "format: 1\nid: m-1\nname: N\nstatus: pending\n---\n";
    const char *bad_date =
        "format: 1\nid: m-1\nname: N\ntarget_date: 2027-02-30\n---\n";
    const char *no_name =
        "format: 1\nid: m-1\nstatus: open\n---\n";

    giza_milestone_init(&ms);
    CHECK(giza_parse_milestone(bad_status, strlen(bad_status), &ms, &perr)
          == GIZA_ERR_PARSE);
    giza_milestone_init(&ms);
    CHECK(giza_parse_milestone(bad_date, strlen(bad_date), &ms, &perr)
          == GIZA_ERR_PARSE);
    giza_milestone_init(&ms);
    CHECK(giza_parse_milestone(no_name, strlen(no_name), &ms, &perr)
          == GIZA_ERR_PARSE);
    giza_milestone_free(&ms);
}

static void test_milestone_store_save_and_load(void) {
    char dir[64];
    giza_workspace_t ws;
    giza_workspace_t loaded;
    giza_milestone_t ms;
    giza_milestone_t *added = NULL;

    CHECK(make_temp_dir(dir));
    CHECK(giza_workspace_create(dir, &ws) == GIZA_OK);

    giza_milestone_init(&ms);
    CHECK(giza_set_str(&ms.id, "m-20270131-001") == GIZA_OK);
    CHECK(giza_set_str(&ms.project_id, "p-20261230-001") == GIZA_OK);
    CHECK(giza_set_str(&ms.name, "Quote sent") == GIZA_OK);
    CHECK(giza_set_str(&ms.baseline_date, "2027-01-31") == GIZA_OK);
    CHECK(giza_set_str(&ms.target_date, "2027-02-14") == GIZA_OK);
    ms.dirty = true;
    CHECK(giza_workspace_add_milestone(&ws, &ms, &added) == GIZA_OK);
    CHECK(added != NULL);
    CHECK(giza_workspace_add_milestone(&ws, &ms, NULL)
          == GIZA_ERR_INVALID); /* ownership moved; id now NULL */
    CHECK(giza_save_milestone(&ws, added, false) == GIZA_OK);
    CHECK(!added->dirty);
    giza_workspace_free(&ws);

    giza_workspace_init(&loaded);
    CHECK(giza_workspace_load(dir, &loaded, NULL) == GIZA_OK);
    CHECK(loaded.milestones_len == 1);
    {
        const giza_milestone_t *found =
            giza_workspace_find_milestone_const(&loaded, "m-20270131-001");
        CHECK(found != NULL);
        if (found != NULL) {
            CHECK_EQ_STR(found->name, "Quote sent");
            CHECK_EQ_STR(found->target_date, "2027-02-14");
            CHECK(found->status == GIZA_MILESTONE_OPEN);
        }
    }
    giza_workspace_free(&loaded);
    remove_dir_recursive(dir);
}

static void test_time_ledger_roundtrip_and_validation(void) {
    const char *raw =
        "id\ttask_id\tproject_id\tstart\tend\tbillable\trevision\t"
        "exported_at\tnote\n"
        "e-20270115-0001\tt-20270115-0001\tp-20260101-001\t"
        "2027-01-15T09:00:00Z\t2027-01-15T10:30:00Z\ttrue\t2\t"
        "2027-01-15T12:00:00Z\tline1\\ttabbed \\\\ path\\nnext line\n"
        "e-20270115-0002\t\t\t2027-01-15T11:00:00Z\t\tfalse\t1\t\t\n";
    giza_parse_err_t perr;
    giza_time_entry_t *entries = NULL;
    size_t entries_len = 0;
    char *formatted = NULL;
    size_t formatted_len = 0;
    giza_time_entry_t *again = NULL;
    size_t again_len = 0;

    memset(&perr, 0, sizeof perr);
    CHECK(giza_parse_time_ledger(raw, strlen(raw), &entries, &entries_len,
                                 &perr) == GIZA_OK);
    CHECK(entries_len == 2);
    CHECK_EQ_STR(entries[0].id, "e-20270115-0001");
    CHECK_EQ_STR(entries[0].task_id, "t-20270115-0001");
    CHECK_EQ_STR(entries[0].project_id, "p-20260101-001");
    CHECK_EQ_STR(entries[0].note, "line1\ttabbed \\ path\nnext line");
    CHECK(entries[0].billable);
    CHECK(entries[0].revision == 2);
    CHECK_EQ_STR(entries[0].exported_at, "2027-01-15T12:00:00Z");
    CHECK(entries[1].task_id == NULL);
    CHECK(entries[1].end == NULL);
    CHECK(!entries[1].billable);

    CHECK(giza_format_time_ledger(entries, entries_len, &formatted,
                                  &formatted_len) == GIZA_OK);
    CHECK(giza_parse_time_ledger(formatted, formatted_len, &again,
                                 &again_len, &perr) == GIZA_OK);
    CHECK(again_len == 2);
    CHECK_EQ_STR(again[0].note, "line1\ttabbed \\ path\nnext line");
    CHECK_EQ_STR(again[0].end, "2027-01-15T10:30:00Z");
    free(formatted);
    giza_time_entries_free(entries, entries_len);
    giza_time_entries_free(again, again_len);

    /* Bad header, wrong field count, end before start, revision 0,
     * and an unknown note escape all fail. */
    const char *bad_header =
        "id\ttask\tproject\tstart\tend\tbillable\trevision\texported\tnote\n";
    const char *short_line =
        "id\ttask_id\tproject_id\tstart\tend\tbillable\trevision\t"
        "exported_at\tnote\n"
        "e-1\tt-1\t\t2027-01-15T09:00:00Z\t2027-01-15T10:00:00Z\ttrue\t1\n";
    const char *end_before_start =
        "id\ttask_id\tproject_id\tstart\tend\tbillable\trevision\t"
        "exported_at\tnote\n"
        "e-1\t\t\t2027-01-15T10:00:00Z\t2027-01-15T09:00:00Z\ttrue\t1\t\t\n";
    const char *zero_revision =
        "id\ttask_id\tproject_id\tstart\tend\tbillable\trevision\t"
        "exported_at\tnote\n"
        "e-1\t\t\t2027-01-15T09:00:00Z\t2027-01-15T10:00:00Z\ttrue\t0\t\t\n";
    const char *bad_escape =
        "id\ttask_id\tproject_id\tstart\tend\tbillable\trevision\t"
        "exported_at\tnote\n"
        "e-1\t\t\t2027-01-15T09:00:00Z\t2027-01-15T10:00:00Z\ttrue\t1\t\t"
        "bad\\xescape\n";

    CHECK(giza_parse_time_ledger(bad_header, strlen(bad_header), &entries,
                                 &entries_len, &perr) == GIZA_ERR_PARSE);
    CHECK(entries == NULL);
    CHECK(giza_parse_time_ledger(short_line, strlen(short_line), &entries,
                                 &entries_len, &perr) == GIZA_ERR_PARSE);
    CHECK(giza_parse_time_ledger(end_before_start,
                                 strlen(end_before_start), &entries,
                                 &entries_len, &perr) == GIZA_ERR_PARSE);
    CHECK(giza_parse_time_ledger(zero_revision, strlen(zero_revision),
                                 &entries, &entries_len,
                                 &perr) == GIZA_ERR_PARSE);
    CHECK(giza_parse_time_ledger(bad_escape, strlen(bad_escape), &entries,
                                 &entries_len, &perr) == GIZA_ERR_PARSE);
}

static void test_time_store_save_load_and_conflict(void) {
    char dir[64];
    char ledger_path[128];
    giza_workspace_t ws;
    giza_workspace_t loaded;
    giza_time_entry_t te;
    giza_time_entry_t *added = NULL;
    char *content = NULL;
    size_t content_len = 0;

    CHECK(make_temp_dir(dir));
    CHECK(giza_workspace_create(dir, &ws) == GIZA_OK);

    giza_time_entry_init(&te);
    CHECK(giza_set_str(&te.id, "e-20270115-0001") == GIZA_OK);
    CHECK(giza_set_str(&te.task_id, "t-20270115-0001") == GIZA_OK);
    CHECK(giza_set_str(&te.start, "2027-01-15T09:00:00Z") == GIZA_OK);
    CHECK(giza_set_str(&te.end, "2027-01-15T10:30:00Z") == GIZA_OK);
    CHECK(giza_set_str(&te.note, "Drafting") == GIZA_OK);
    te.billable = true;
    CHECK(giza_workspace_add_time_entry(&ws, &te, &added) == GIZA_OK);
    CHECK(added != NULL);
    giza_time_entry_free(&te);
    CHECK(giza_save_time_entries(&ws) == GIZA_OK);
    giza_workspace_free(&ws);

    snprintf(ledger_path, sizeof ledger_path, "%s/time/2027-01.tsv", dir);
    content = tam_fs_read(ledger_path, 65536, &content_len);
    CHECK(content != NULL);
    CHECK(strstr(content, "e-20270115-0001") != NULL);
    free(content);

    giza_workspace_init(&loaded);
    CHECK(giza_workspace_load(dir, &loaded, NULL) == GIZA_OK);
    CHECK(loaded.time_entries_len == 1);
    {
        const giza_time_entry_t *found =
            giza_workspace_find_time_entry_const(&loaded,
                                                 "e-20270115-0001");
        CHECK(found != NULL);
        if (found != NULL) {
            CHECK_EQ_STR(found->note, "Drafting");
            CHECK(found->billable);
            CHECK(found->revision == 1);
        }
    }

    /* An external edit makes the next save of that month a conflict. */
    CHECK(write_raw_file(ledger_path,
                         "id\ttask_id\tproject_id\tstart\tend\tbillable\t"
                         "revision\texported_at\tnote\n"
                         "e-20270115-0001\tt-20270115-0001\t\t"
                         "2027-01-15T09:00:00Z\t2027-01-15T10:30:00Z\t"
                         "true\t1\t\texternally changed\n"));
    CHECK(giza_workspace_time_touch_month(&loaded, "2027-01") == GIZA_OK);
    CHECK(giza_save_time_month(&loaded, "2027-01", false) ==
          GIZA_ERR_CONFLICT);
    giza_workspace_free(&loaded);

    /* An entry filed under the wrong month fails the load. */
    snprintf(ledger_path, sizeof ledger_path, "%s/time/2027-02.tsv", dir);
    CHECK(write_raw_file(ledger_path,
                         "id\ttask_id\tproject_id\tstart\tend\tbillable\t"
                         "revision\texported_at\tnote\n"
                         "e-20270115-0002\t\t\t2027-01-15T11:00:00Z\t"
                         "2027-01-15T12:00:00Z\tfalse\t1\t\t\n"));
    giza_workspace_init(&loaded);
    CHECK(giza_workspace_load(dir, &loaded, NULL) == GIZA_ERR_PARSE);
    remove_dir_recursive(dir);
}

int main(void) {
    test_date_and_id_validation();
    test_task_roundtrip_and_unknown_fields();
    test_project_and_config_roundtrip();
    test_higher_format_version_readonly();
    test_blocked_by_cycles();
    test_atomic_save_and_stray_tmp();
    test_conflict_detection_and_resolution();
    test_clean_workspace_restore();
    test_repeat_rule_parsing();
    test_milestone_roundtrip_and_validation();
    test_milestone_store_save_and_load();
    test_time_ledger_roundtrip_and_validation();
    test_time_store_save_load_and_conflict();

    if (g_failures > 0) {
        fprintf(stderr, "test_core: %d failure(s)\n", g_failures);
        return 1;
    }
    printf("test_core: all 13 test groups passed\n");
    return 0;
}
