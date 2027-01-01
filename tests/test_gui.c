/* Offscreen tests for tam-giza window mode (--gui) on tam-atom.
 * Exercises tab switching, selection persistence, detail toggle,
 * capture, clarify/edit validation, resume/body edits, done with
 * unblocking, conflict handling, read-only format refusal, live
 * external-change checks, and narrow-window rendering without a
 * Wayland compositor. test_parity_actions adds the 0.2.1 --tui
 * counterparts; tests/test_parity.c covers the cross-mode loop. */

#include <dirent.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atom/draw.h>
#include <atom/ui.h>
#include <tam.h>

#include "giza_gui.h"
#include "giza_model.h"
#include "giza_presenter.h"
#include "giza_store.h"

static int g_checks = 0;
static int g_failures = 0;

static void check(bool cond, const char *what, int line)
{
    g_checks++;
    if (!cond) {
        g_failures++;
        fprintf(stderr, "FAIL line %d: %s\n", line, what);
    }
}

#define CHECK(c) check((c), #c, __LINE__)

static void remove_tree(const char *path)
{
    struct stat st;
    if (lstat(path, &st) != 0) return;
    if (S_ISDIR(st.st_mode)) {
        DIR *dp = opendir(path);
        if (dp != NULL) {
            struct dirent *de;
            while ((de = readdir(dp)) != NULL) {
                char *child;
                if (strcmp(de->d_name, ".") == 0 ||
                    strcmp(de->d_name, "..") == 0)
                    continue;
                child = tam_path_join(path, de->d_name);
                if (child != NULL) {
                    remove_tree(child);
                    free(child);
                }
            }
            closedir(dp);
        }
        rmdir(path);
    } else {
        unlink(path);
    }
}

static void write_file(const char *path, const char *content)
{
    FILE *fp = fopen(path, "wb");
    CHECK(fp != NULL);
    if (fp != NULL) {
        CHECK(fwrite(content, 1, strlen(content), fp) == strlen(content));
        fclose(fp);
    }
}

static char *read_file(const char *path)
{
    FILE *fp = fopen(path, "rb");
    long n;
    char *buf;
    if (fp == NULL) return NULL;
    fseek(fp, 0, SEEK_END);
    n = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    buf = malloc((size_t)n + 1);
    if (buf == NULL) { fclose(fp); return NULL; }
    if (n > 0 && fread(buf, 1, (size_t)n, fp) != (size_t)n) {
        free(buf);
        fclose(fp);
        return NULL;
    }
    buf[n] = '\0';
    fclose(fp);
    return buf;
}

static int count_conflicts(const char *ws_dir)
{
    char *tasks = tam_path_join(ws_dir, "tasks");
    DIR *dp;
    struct dirent *de;
    int count = 0;

    if (tasks == NULL) return 0;
    dp = opendir(tasks);
    free(tasks);
    if (dp == NULL) return 0;
    while ((de = readdir(dp)) != NULL) {
        if (strstr(de->d_name, ".conflict-") != NULL) count++;
    }
    closedir(dp);
    return count;
}

static void seed_workspace(const char *ws_dir)
{
    giza_workspace_t ws;
    char *p;

    giza_workspace_init(&ws);
    CHECK(giza_workspace_create(ws_dir, &ws) == GIZA_OK);
    giza_workspace_free(&ws);

    p = tam_path_join(ws_dir, "projects/harbor.md");
    write_file(p,
               "format: 1\n"
               "id: p-20261230-001\n"
               "slug: harbor\n"
               "name: Harbor Roasters\n"
               "status: active\n"
               "wip_limit: 1\n"
               "created_at: 2026-12-30T10:00:00Z\n"
               "updated_at: 2026-12-30T10:00:00Z\n"
               "---\n"
               "Client notes.\n");
    free(p);

    /* Today task (doing) with unknown field and body. */
    p = tam_path_join(ws_dir, "tasks/t-20261230-0001.md");
    write_file(p,
               "format: 1\n"
               "id: t-20261230-0001\n"
               "title: Draft launch checklist\n"
               "state: doing\n"
               "project: p-20261230-001\n"
               "priority: high\n"
               "due: 2026-12-31\n"
               "resume_note: Finish pricing row\n"
               "x_custom_keep: preserve-me\n"
               "created_at: 2026-12-20T10:00:00Z\n"
               "updated_at: 2026-12-30T10:00:00Z\n"
               "---\n"
               "First body line.\n"
               "Second body line.\n");
    free(p);

    /* Blocked task waiting on task 0001. */
    p = tam_path_join(ws_dir, "tasks/t-20261230-0002.md");
    write_file(p,
               "format: 1\n"
               "id: t-20261230-0002\n"
               "title: Send final invoice\n"
               "state: next\n"
               "project: p-20261230-001\n"
               "blocked_by: t-20261230-0001\n"
               "created_at: 2026-12-20T10:00:00Z\n"
               "updated_at: 2026-12-30T10:00:00Z\n"
               "---\n");
    free(p);

    /* Inbox task. */
    p = tam_path_join(ws_dir, "tasks/t-20261230-0003.md");
    write_file(p,
               "format: 1\n"
               "id: t-20261230-0003\n"
               "title: Pick up roast beans\n"
               "state: inbox\n"
               "created_at: 2026-12-30T10:00:00Z\n"
               "updated_at: 2026-12-30T10:00:00Z\n"
               "---\n");
    free(p);

    /* Stale task. */
    p = tam_path_join(ws_dir, "tasks/t-20261201-0004.md");
    write_file(p,
               "format: 1\n"
               "id: t-20261201-0004\n"
               "title: Revisit packaging vendor\n"
               "state: next\n"
               "created_at: 2026-12-01T10:00:00Z\n"
               "updated_at: 2026-12-01T10:00:00Z\n"
               "---\n");
    free(p);

    /* Newer-format read-only task. */
    p = tam_path_join(ws_dir, "tasks/t-20261230-0005.md");
    write_file(p,
               "format: 99\n"
               "id: t-20261230-0005\n"
               "title: Future schema task\n"
               "state: next\n"
               "scheduled: 2026-12-31\n"
               "created_at: 2026-12-30T10:00:00Z\n"
               "updated_at: 2026-12-30T10:00:00Z\n"
               "---\n");
    free(p);
}

static bool has_ink(const struct atom_surface *s)
{
    uint32_t first;
    if (s == NULL || s->w <= 0 || s->h <= 0 || s->px == NULL) return false;
    first = s->px[0];
    for (int y = 0; y < s->h; y++) {
        for (int x = 0; x < s->w; x++) {
            if (s->px[(size_t)y * (size_t)s->stride + (size_t)x] != first)
                return true;
        }
    }
    return false;
}

static void test_navigation_and_render(const char *ws_dir)
{
    atom_widget *win = atom_win_offscreen(960, 680, 120);
    char err[256] = "";
    giza_gui_app_t *app;
    tam_key_event_t key;
    const struct atom_surface *surf;

    CHECK(win != NULL);
    app = giza_gui_app_open(win, ws_dir, "2026-12-31", false, err, sizeof(err));
    CHECK(app != NULL);
    if (app == NULL) {
        fprintf(stderr, "open error: %s\n", err);
        atom_del(win);
        return;
    }

    CHECK(giza_gui_app_tab(app) == GIZA_TAB_TODAY);
    CHECK(giza_gui_app_row_count(app) == 2); /* 0001 + 0005 */
    surf = atom_win_render(win);
    CHECK(has_ink(surf));

    /* Switch tabs via Alt+1..Alt+7 and Alt+N / Alt+P. */
    memset(&key, 0, sizeof(key));
    key.type = TAM_KEY_CHAR;
    key.mods = TAM_MOD_ALT;
    key.codepoint = '1';
    CHECK(giza_gui_app_key(app, &key));
    CHECK(giza_gui_app_tab(app) == GIZA_TAB_INBOX);
    CHECK(giza_gui_app_row_count(app) == 1);

    key.codepoint = '4';
    CHECK(giza_gui_app_key(app, &key));
    CHECK(giza_gui_app_tab(app) == GIZA_TAB_WAITING);
    CHECK(giza_gui_app_row_count(app) == 1);
    CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0002") == 0);

    key.codepoint = '5';
    CHECK(giza_gui_app_key(app, &key));
    CHECK(giza_gui_app_tab(app) == GIZA_TAB_PROJECTS);
    CHECK(giza_gui_app_row_count(app) == 1);

    key.codepoint = '6';
    CHECK(giza_gui_app_key(app, &key));
    CHECK(giza_gui_app_tab(app) == GIZA_TAB_STALE);
    CHECK(giza_gui_app_row_count(app) == 1);

    key.codepoint = '2';
    CHECK(giza_gui_app_key(app, &key));
    CHECK(giza_gui_app_tab(app) == GIZA_TAB_TODAY);
    CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0001") == 0);

    /* Move selection down and verify detail toggle. */
    memset(&key, 0, sizeof(key));
    key.type = TAM_KEY_CHAR;
    key.codepoint = 'j';
    CHECK(giza_gui_app_key(app, &key));
    CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0005") == 0);

    key.codepoint = 'k';
    CHECK(giza_gui_app_key(app, &key));
    CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0001") == 0);

    key.type = TAM_KEY_ENTER;
    key.codepoint = 0;
    CHECK(giza_gui_app_key(app, &key));
    CHECK(giza_gui_app_in_detail(app));
    surf = atom_win_render(win);
    CHECK(has_ink(surf));

    key.type = TAM_KEY_ESC;
    CHECK(giza_gui_app_key(app, &key));
    CHECK(!giza_gui_app_in_detail(app));

    /* Next-tab / previous-tab. */
    giza_gui_app_action(app, "next-tab");
    CHECK(giza_gui_app_tab(app) == GIZA_TAB_NEXT);
    giza_gui_app_action(app, "previous-tab");
    CHECK(giza_gui_app_tab(app) == GIZA_TAB_TODAY);

    /* Narrow-window render check (640x480). */
    {
        atom_widget *small = atom_win_offscreen(640, 480, 120);
        giza_gui_app_t *sapp = giza_gui_app_open(small, ws_dir, "2026-12-31",
                                                 false, err, sizeof(err));
        CHECK(sapp != NULL);
        if (sapp != NULL) {
            CHECK(has_ink(atom_win_render(small)));
            giza_gui_app_free(sapp);
        }
        atom_del(small);
    }

    giza_gui_app_free(app);
    atom_del(win);
}

static void test_mutations_and_conflicts(const char *ws_dir)
{
    atom_widget *win = atom_win_offscreen(960, 680, 120);
    char err[256] = "";
    giza_gui_app_t *app;
    char *tpath;
    char *text;

    app = giza_gui_app_open(win, ws_dir, "2026-12-31", false, err, sizeof(err));
    CHECK(app != NULL);
    if (app == NULL) { atom_del(win); return; }

    /* Capture new task. */
    CHECK(giza_gui_app_capture(app, "Call printer") == 0);
    giza_gui_app_action(app, "tab-1");
    CHECK(giza_gui_app_row_count(app) == 2);

    /* Invalid edit rejected without mutating task. */
    giza_gui_app_action(app, "tab-2");
    CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0001") == 0);
    CHECK(giza_gui_app_edit_fields(app, "bogus", "harbor", "high",
                                   "", "2026-12-31", "", "", "r", "a") < 0);
    CHECK(strstr(giza_gui_app_status(app), "invalid state") != NULL);

    /* Valid edit preserves unknown field x_custom_keep. */
    CHECK(giza_gui_app_edit_fields(app, "doing", "harbor", "high",
                                   "2026-12-31", "2027-01-05", "", "",
                                   "Updated cue", "launch, urgent") == 0);
    CHECK(giza_gui_app_set_resume(app, "Resume after call") == 0);
    CHECK(giza_gui_app_set_body(app, "Updated body line.\n") == 0);
    tpath = tam_path_join(ws_dir, "tasks/t-20261230-0001.md");
    text = read_file(tpath);
    CHECK(text != NULL);
    if (text != NULL) {
        CHECK(strstr(text, "x_custom_keep: preserve-me") != NULL);
        CHECK(strstr(text, "Resume after call") != NULL);
        CHECK(strstr(text, "Updated body line.") != NULL);
        CHECK(strstr(text, "launch, urgent") != NULL);
        free(text);
    }

    /* Read-only newer-format task refuses edits. */
    giza_gui_app_action(app, "down");
    CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0005") == 0);
    CHECK(giza_gui_app_set_resume(app, "nope") < 0);
    CHECK(strstr(giza_gui_app_status(app), "read-only") != NULL);

    /* Clean external change reloads cleanly without losing selection ID. */
    {
        char *p3 = tam_path_join(ws_dir, "tasks/t-20261230-0003.md");
        write_file(p3,
                   "format: 1\n"
                   "id: t-20261230-0003\n"
                   "title: Pick up roast beans (updated)\n"
                   "state: inbox\n"
                   "created_at: 2026-12-30T10:00:00Z\n"
                   "updated_at: 2026-12-31T12:00:00Z\n"
                   "---\n");
        free(p3);
    }
    CHECK(giza_gui_app_check_external(app) == 1);
    CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0005") == 0);

    /* Stray tmp and conflict files are ignored by check_external. */
    {
        char *tmpf = tam_path_join(ws_dir, "tasks/t-20261230-0001.md.tmp.123");
        write_file(tmpf, "partial");
        CHECK(giza_gui_app_check_external(app) == 0);
        unlink(tmpf);
        free(tmpf);
    }

    /* External conflict on save prompts and writes a unique sidecar. */
    giza_gui_app_action(app, "up");
    CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0001") == 0);
    write_file(tpath,
               "format: 1\n"
               "id: t-20261230-0001\n"
               "title: External edit won\n"
               "state: doing\n"
               "project: p-20261230-001\n"
               "due: 2026-12-31\n"
               "created_at: 2026-12-20T10:00:00Z\n"
               "updated_at: 2026-12-31T15:00:00Z\n"
               "---\n"
               "Disk body.\n");
    CHECK(giza_gui_app_set_body(app, "Local conflicting body.\n") == 1);
    CHECK(giza_gui_app_conflict_pending(app));
    CHECK(count_conflicts(ws_dir) == 0);
    giza_gui_app_answer_conflict(app, true);
    CHECK(!giza_gui_app_conflict_pending(app));
    CHECK(count_conflicts(ws_dir) == 1);
    CHECK(giza_gui_app_check_external(app) == 0);

    /* Complete task 0001 and verify dependent 0002 is reported unblocked. */
    giza_gui_app_action(app, "done");
    CHECK(strstr(giza_gui_app_status(app), "t-20261230-0002") != NULL);

    free(tpath);
    giza_gui_app_free(app);
    atom_del(win);
}

/* 0.2.1 parity: the --gui counterparts of the test_tui scenarios
 * (pause notice, paging, pane toggle, blank-clears edit fields,
 * project filter set/clear, search submit/cancel, cancel-task
 * confirmation, modal cancels leaving disk unchanged, reload
 * success/failure, conflict keep-edits and copy-failure retry,
 * commands menu, quit, tiny-window render). Done-with-unblocking,
 * capture/edit/resume/body saves, clean external reload, stray-file
 * filtering, and the conflict sidecar are covered above. */
static void test_parity_actions(const char *ws_dir)
{
    atom_widget *win = atom_win_offscreen(960, 680, 120);
    char err[256] = "";
    giza_gui_app_t *app;
    tam_key_event_t key;
    char *tpath = tam_path_join(ws_dir, "tasks/t-20261230-0001.md");
    char *text;

    app = giza_gui_app_open(win, ws_dir, "2026-12-31", false, err, sizeof(err));
    CHECK(app != NULL);
    if (app == NULL) { free(tpath); atom_del(win); return; }

    /* Pause is a text-terminal action; the window says so. */
    giza_gui_app_action(app, "pause");
    CHECK(strstr(giza_gui_app_status(app), "pause is only") != NULL);

    /* Paging, first, and last clamp within the Today rows. */
    giza_gui_app_action(app, "last");
    CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0005") == 0);
    giza_gui_app_action(app, "page-down");
    CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0005") == 0);
    giza_gui_app_action(app, "first");
    CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0001") == 0);
    giza_gui_app_action(app, "page-up");
    CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0001") == 0);

    /* Tab toggles list/detail like Enter; Escape backs out. */
    giza_gui_app_action(app, "next-pane");
    CHECK(giza_gui_app_in_detail(app));
    giza_gui_app_action(app, "next-pane");
    CHECK(!giza_gui_app_in_detail(app));
    giza_gui_app_action(app, "previous-pane");
    CHECK(giza_gui_app_in_detail(app));
    giza_gui_app_action(app, "cancel");
    CHECK(!giza_gui_app_in_detail(app));

    /* Blank capture is refused, as the TUI prompt refuses it. */
    CHECK(giza_gui_app_capture(app, "") < 0);
    CHECK(strstr(giza_gui_app_status(app), "blank") != NULL);

    /* Blank optional edit fields clear; seeded values round-trip. */
    CHECK(giza_gui_app_edit_fields(app, "doing", "", "high",
                                   "", "", "", "", "", "") == 0);
    text = read_file(tpath);
    CHECK(text != NULL);
    if (text != NULL) {
        CHECK(strstr(text, "project:") == NULL);
        CHECK(strstr(text, "resume_note:") == NULL);
        CHECK(strstr(text, "due:") == NULL);
        free(text);
    }
    CHECK(giza_gui_app_edit_fields(app, "doing", "harbor", "high",
                                   "", "2026-12-31", "", "",
                                   "Finish pricing row", "") == 0);

    /* Projects: Enter filters Today by the project, Escape clears. */
    giza_gui_app_action(app, "tab-5");
    CHECK(giza_gui_app_tab(app) == GIZA_TAB_PROJECTS);
    giza_gui_app_action(app, "open");
    CHECK(giza_gui_app_tab(app) == GIZA_TAB_TODAY);
    CHECK(strstr(giza_gui_app_status(app), "showing project harbor") != NULL);
    CHECK(giza_gui_app_row_count(app) == 1);
    giza_gui_app_action(app, "cancel");
    CHECK(strstr(giza_gui_app_status(app), "project filter cleared") != NULL);
    CHECK(giza_gui_app_row_count(app) == 2);

    /* Search: cancel keeps the tab; submit lands on the Search tab;
     * an empty query clears the text and shows every open task. */
    giza_gui_app_search(app, NULL);
    CHECK(giza_gui_app_tab(app) == GIZA_TAB_TODAY);
    CHECK(giza_gui_app_search_text(app) == NULL);
    giza_gui_app_search(app, "invoice");
    CHECK(giza_gui_app_tab(app) == GIZA_TAB_SEARCH);
    CHECK(strcmp(giza_gui_app_search_text(app), "invoice") == 0);
    CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0002") == 0);
    giza_gui_app_search(app, "");
    CHECK(giza_gui_app_tab(app) == GIZA_TAB_SEARCH);
    CHECK(giza_gui_app_search_text(app) == NULL);
    CHECK(giza_gui_app_row_count(app) == 5);

    /* Cancel task asks first: No keeps it, Yes cancels it on disk.
     * Each confirm gets a fresh window: tam-atom allows one active
     * modal per window, and answering via the helper bypasses the
     * widget close that would free the confirm dialog. */
    {
        char *p3 = tam_path_join(ws_dir, "tasks/t-20261230-0003.md");
        for (int answer = 0; answer <= 1; answer++) {
            atom_widget *win2 = atom_win_offscreen(960, 680, 120);
            giza_gui_app_t *app2 = giza_gui_app_open(win2, ws_dir,
                                                     "2026-12-31", false,
                                                     err, sizeof(err));
            CHECK(app2 != NULL);
            if (app2 != NULL) {
                giza_gui_app_action(app2, "tab-1");
                CHECK(strcmp(giza_gui_app_selected_id(app2),
                             "t-20261230-0003") == 0);
                giza_gui_app_action(app2, "cancel-task");
                CHECK(giza_gui_app_modal_open(app2));
                giza_gui_app_answer_cancel(app2, answer != 0);
                CHECK(!giza_gui_app_modal_open(app2));
                text = read_file(p3);
                CHECK(text != NULL &&
                      strstr(text, answer ? "state: cancelled"
                                          : "state: inbox") != NULL);
                free(text);
                giza_gui_app_free(app2);
            }
            atom_del(win2);
        }
        free(p3);
    }

    /* Modal cancels (new/edit/resume/body/guide) change nothing. */
    giza_gui_app_action(app, "tab-2");
    CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0001") == 0);
    text = read_file(tpath);
    CHECK(text != NULL);
    giza_gui_app_action(app, "new");
    CHECK(giza_gui_app_modal_open(app));
    giza_gui_app_cancel_modal(app);
    CHECK(!giza_gui_app_modal_open(app));
    giza_gui_app_action(app, "edit");
    CHECK(giza_gui_app_modal_open(app));
    giza_gui_app_cancel_modal(app);
    CHECK(!giza_gui_app_modal_open(app));
    giza_gui_app_action(app, "resume-note");
    CHECK(giza_gui_app_modal_open(app));
    giza_gui_app_cancel_modal(app);
    CHECK(!giza_gui_app_modal_open(app));
    giza_gui_app_action(app, "edit-body");
    CHECK(giza_gui_app_modal_open(app));
    giza_gui_app_cancel_modal(app);
    CHECK(!giza_gui_app_modal_open(app));
    {
        char *after = read_file(tpath);
        CHECK(after != NULL && text != NULL && strcmp(after, text) == 0);
        free(after);
    }
    free(text);
    /* The shared Guide is no dialog of the program's; again closes it. */
    giza_gui_app_action(app, "guidance");
    CHECK(!giza_gui_app_modal_open(app));
    CHECK(has_ink(atom_win_render(win)));
    giza_gui_app_action(app, "guidance");

    /* Commands menu opens over the list and renders. */
    giza_gui_app_action(app, "execute");
    CHECK(has_ink(atom_win_render(win)));

    /* Reload: a parse failure keeps the in-memory workspace; a
     * clean reload reports and keeps the selection. */
    {
        char *p4 = tam_path_join(ws_dir, "tasks/t-20261201-0004.md");
        char *before = read_file(p4);
        write_file(p4, "this is not a task file\n");
        giza_gui_app_action(app, "reload");
        CHECK(strstr(giza_gui_app_status(app), "reload failed") != NULL);
        CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0001") == 0);
        CHECK(before != NULL);
        if (before != NULL) {
            write_file(p4, before);
            free(before);
        }
        giza_gui_app_action(app, "reload");
        CHECK(strstr(giza_gui_app_status(app), "workspace reloaded") != NULL);
        CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0001") == 0);
        free(p4);
    }

    /* Conflict answered No keeps local edits in memory (disk still
     * holds the external version); check_external then reloads.
     * Fresh window per confirm, as with cancel-task above. */
    {
        atom_widget *win2 = atom_win_offscreen(960, 680, 120);
        giza_gui_app_t *app2 = giza_gui_app_open(win2, ws_dir,
                                                 "2026-12-31", false,
                                                 err, sizeof(err));
        CHECK(app2 != NULL);
        if (app2 != NULL) {
            giza_gui_app_action(app2, "tab-2");
            CHECK(strcmp(giza_gui_app_selected_id(app2),
                         "t-20261230-0001") == 0);
            write_file(tpath,
                       "format: 1\n"
                       "id: t-20261230-0001\n"
                       "title: External edit won\n"
                       "state: doing\n"
                       "project: p-20261230-001\n"
                       "due: 2026-12-31\n"
                       "created_at: 2026-12-20T10:00:00Z\n"
                       "updated_at: 2026-12-31T15:00:00Z\n"
                       "---\n"
                       "Disk body.\n");
            CHECK(giza_gui_app_set_body(app2, "Local conflicting body.\n") == 1);
            CHECK(giza_gui_app_conflict_pending(app2));
            giza_gui_app_answer_conflict(app2, false);
            CHECK(!giza_gui_app_conflict_pending(app2));
            CHECK(count_conflicts(ws_dir) == 0);
            CHECK(strstr(giza_gui_app_status(app2), "Conflict kept") != NULL);
            text = read_file(tpath);
            CHECK(text != NULL && strstr(text, "External edit won") != NULL);
            free(text);
            CHECK(giza_gui_app_check_external(app2) == 1);
            giza_gui_app_free(app2);
        }
        atom_del(win2);
    }

    /* Conflict-copy failure keeps the prompt for a retry, as in
     * --tui: block the tasks directory, fail, unblock, succeed. */
    {
        char *tasks = tam_path_join(ws_dir, "tasks");
        char *backup = tam_path_join(ws_dir, "backup");
        atom_widget *win2 = atom_win_offscreen(960, 680, 120);
        giza_gui_app_t *app2 = giza_gui_app_open(win2, ws_dir,
                                                 "2026-12-31", false,
                                                 err, sizeof(err));
        CHECK(app2 != NULL);
        if (app2 != NULL) {
            giza_gui_app_action(app2, "tab-2");
            CHECK(strcmp(giza_gui_app_selected_id(app2),
                         "t-20261230-0001") == 0);
            write_file(tpath,
                       "format: 1\n"
                       "id: t-20261230-0001\n"
                       "title: External again\n"
                       "state: doing\n"
                       "project: p-20261230-001\n"
                       "due: 2026-12-31\n"
                       "created_at: 2026-12-20T10:00:00Z\n"
                       "updated_at: 2026-12-31T16:00:00Z\n"
                       "---\n"
                       "Disk body two.\n");
            CHECK(giza_gui_app_set_body(app2, "Local body two.\n") == 1);
            CHECK(rename(tasks, backup) == 0);
            write_file(tasks, "blocked");
            giza_gui_app_answer_conflict(app2, true);
            CHECK(giza_gui_app_conflict_pending(app2));
            CHECK(strstr(giza_gui_app_status(app2),
                         "conflict copy failed") != NULL);
            CHECK(unlink(tasks) == 0);
            CHECK(rename(backup, tasks) == 0);
            giza_gui_app_answer_conflict(app2, true);
            CHECK(!giza_gui_app_conflict_pending(app2));
            CHECK(count_conflicts(ws_dir) == 1);
            CHECK(giza_gui_app_check_external(app2) == 0);
            giza_gui_app_free(app2);
        }
        atom_del(win2);
        free(tasks);
        free(backup);
    }

    /* Tiny window still renders list and detail (craft floor). */
    {
        atom_widget *tiny = atom_win_offscreen(320, 240, 120);
        giza_gui_app_t *tapp = giza_gui_app_open(tiny, ws_dir, "2026-12-31",
                                                 false, err, sizeof(err));
        CHECK(tapp != NULL);
        if (tapp != NULL) {
            CHECK(has_ink(atom_win_render(tiny)));
            giza_gui_app_action(tapp, "open");
            CHECK(giza_gui_app_in_detail(tapp));
            CHECK(has_ink(atom_win_render(tiny)));
            giza_gui_app_free(tapp);
        }
        atom_del(tiny);
    }

    /* Quit by key, as in --tui. */
    memset(&key, 0, sizeof(key));
    key.type = TAM_KEY_CHAR;
    key.codepoint = 'q';
    CHECK(giza_gui_app_key(app, &key));
    CHECK(giza_gui_app_quit(app));

    free(tpath);
    giza_gui_app_free(app);
    atom_del(win);
}

int main(void)
{
    char tmpl[] = "/tmp/tam-giza-gui-test.XXXXXX";
    char *ws_dir = mkdtemp(tmpl);

    CHECK(ws_dir != NULL);
    if (ws_dir == NULL) return 1;
    CHECK(atom_init() == 0);
    seed_workspace(ws_dir);
    test_navigation_and_render(ws_dir);
    test_mutations_and_conflicts(ws_dir);
    atom_shutdown();
    remove_tree(ws_dir);

    /* Parity slice on its own seeded workspace (seed_workspace
     * paths are fixed, so it cannot share the mutated one). */
    {
        char tmpl2[] = "/tmp/tam-giza-gui-parity.XXXXXX";
        char *ws2 = mkdtemp(tmpl2);
        CHECK(ws2 != NULL);
        if (ws2 != NULL) {
            CHECK(atom_init() == 0);
            seed_workspace(ws2);
            test_parity_actions(ws2);
            atom_shutdown();
            remove_tree(ws2);
        }
    }

    printf("test_gui: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
