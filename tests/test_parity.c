/* Cross-mode round-trip tests (plans/P03-window-mode.md, 0.2.1):
 * one workspace is edited in --tui, reopened in --gui, edited
 * back, and reopened in --tui. IDs, blocking links, unknown
 * fields, tags, resume note, and body must survive both hops.
 * Both front ends run headlessly: --tui on an in-memory screen,
 * --gui on an offscreen tam-atom window. */

#include <dirent.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atom/ui.h>
#include <tam.h>
#include <tam_tui.h>
#include <tam_tty.h>

#include "giza_format.h"
#include "giza_gui.h"
#include "giza_model.h"
#include "giza_presenter.h"
#include "giza_store.h"
#include "giza_tui.h"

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
                char child[1024];
                if (strcmp(de->d_name, ".") == 0 ||
                    strcmp(de->d_name, "..") == 0)
                    continue;
                snprintf(child, sizeof(child), "%s/%s", path, de->d_name);
                remove_tree(child);
            }
            closedir(dp);
        }
        rmdir(path);
    } else {
        unlink(path);
    }
}

static void write_file(const char *dir, const char *rel, const char *text)
{
    char path[1024];
    FILE *fp;

    snprintf(path, sizeof(path), "%s/%s", dir, rel);
    fp = fopen(path, "w");
    CHECK(fp != NULL);
    if (fp != NULL) {
        fputs(text, fp);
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

static bool contains_len(const char *hay, size_t hay_len, const char *needle)
{
    size_t nlen = strlen(needle);
    if (hay == NULL || nlen == 0 || hay_len < nlen) return false;
    for (size_t i = 0; i + nlen <= hay_len; i++) {
        if (memcmp(hay + i, needle, nlen) == 0) return true;
    }
    return false;
}

static void seed_workspace(const char *dir)
{
    giza_workspace_t ws;

    giza_workspace_init(&ws);
    CHECK(giza_workspace_create(dir, &ws) == GIZA_OK);
    giza_workspace_free(&ws);
    write_file(dir, "projects/p-20261230-001.md",
               "format: 1\n"
               "id: p-20261230-001\n"
               "slug: harbor\n"
               "name: Harbor Roasters\n"
               "status: active\n"
               "created_at: 2026-12-30T10:00:00Z\n"
               "updated_at: 2026-12-30T10:00:00Z\n"
               "---\n"
               "Client notes.\n");
    write_file(dir, "tasks/t-20261230-0001.md",
               "format: 1\n"
               "id: t-20261230-0001\n"
               "title: Draft launch checklist\n"
               "state: doing\n"
               "project: p-20261230-001\n"
               "priority: high\n"
               "due: 2026-12-31\n"
               "resume_note: Finish pricing row\n"
               "tags: launch, urgent\n"
               "x_custom_keep: preserve-me\n"
               "created_at: 2026-12-20T10:00:00Z\n"
               "updated_at: 2026-12-30T10:00:00Z\n"
               "---\n"
               "First body line.\n"
               "Second body line.\n");
    write_file(dir, "tasks/t-20261230-0002.md",
               "format: 1\n"
               "id: t-20261230-0002\n"
               "title: Send final invoice\n"
               "state: next\n"
               "project: p-20261230-001\n"
               "blocked_by: t-20261230-0001\n"
               "created_at: 2026-12-20T10:00:00Z\n"
               "updated_at: 2026-12-30T10:00:00Z\n"
               "---\n");
    write_file(dir, "tasks/t-20261230-0003.md",
               "format: 1\n"
               "id: t-20261230-0003\n"
               "title: Pick up roast beans\n"
               "state: inbox\n"
               "created_at: 2026-12-30T10:00:00Z\n"
               "updated_at: 2026-12-30T10:00:00Z\n"
               "---\n");
}

/* Reload the workspace from disk and verify task 0001's shared
 * fields plus task 0002's blocking link survived the last hop. */
static void verify_on_disk(const char *dir, const char *want_priority,
                           const char *want_resume, const char *want_due,
                           const char *want_body)
{
    giza_workspace_t ws;
    giza_parse_err_t perr;
    const giza_task_t *t1;
    const giza_task_t *t2;
    bool have_unknown = false;

    giza_workspace_init(&ws);
    memset(&perr, 0, sizeof(perr));
    CHECK(giza_workspace_load(dir, &ws, &perr) == GIZA_OK);
    t1 = giza_workspace_find_task_const(&ws, "t-20261230-0001");
    t2 = giza_workspace_find_task_const(&ws, "t-20261230-0002");
    CHECK(t1 != NULL);
    CHECK(t2 != NULL);
    if (t1 != NULL) {
        CHECK(t1->state == GIZA_TASK_DOING);
        CHECK(strcmp(giza_priority_to_str(t1->priority),
                     want_priority) == 0);
        CHECK(t1->resume_note != NULL &&
              strcmp(t1->resume_note, want_resume) == 0);
        CHECK(t1->due != NULL && strcmp(t1->due, want_due) == 0);
        CHECK(t1->project_id != NULL &&
              strcmp(t1->project_id, "p-20261230-001") == 0);
        CHECK(contains_len(t1->body, t1->body_len, want_body));
        CHECK(giza_str_list_contains(&t1->tags, "launch"));
        CHECK(giza_str_list_contains(&t1->tags, "urgent"));
        for (size_t i = 0; i < t1->unknown_fields.len; i++) {
            if (t1->unknown_fields.items[i].key != NULL &&
                strcmp(t1->unknown_fields.items[i].key,
                       "x_custom_keep") == 0 &&
                t1->unknown_fields.items[i].value != NULL &&
                strcmp(t1->unknown_fields.items[i].value,
                       "preserve-me") == 0)
                have_unknown = true;
        }
        CHECK(have_unknown);
    }
    if (t2 != NULL) {
        CHECK(giza_str_list_contains(&t2->blocked_by, "t-20261230-0001"));
        CHECK(t2->state == GIZA_TASK_NEXT);
    }
    giza_workspace_free(&ws);
}

/* ---- minimal --tui driver (same shape as tests/test_tui.c) ---- */

#define MAX_ROWS 24
#define ROW_TEXT 320

static char screen_text[MAX_ROWS][ROW_TEXT];

static void snapshot(const tam_tui_t *tui)
{
    tam_tui_rect_t screen = tam_tui_screen(tui);
    int rows = screen.rows > MAX_ROWS ? MAX_ROWS : screen.rows;
    for (int y = 0; y < rows; y++) {
        size_t pos = 0;
        screen_text[y][0] = '\0';
        for (int x = 0; x < screen.cols; x++) {
            tam_tui_cell_t cell;
            size_t n;
            if (!tam_tui_cell(tui, y, x, &cell)) break;
            n = strlen(cell.text);
            if (pos + n >= ROW_TEXT) break;
            memcpy(screen_text[y] + pos, cell.text, n);
            pos += n;
            screen_text[y][pos] = '\0';
        }
    }
}

static bool screen_has(const char *text)
{
    for (int y = 0; y < MAX_ROWS; y++) {
        if (strstr(screen_text[y], text) != NULL) return true;
    }
    return false;
}

typedef struct {
    giza_tui_app_t *app;
    tam_tui_t *tui;
} session_t;

static void send(session_t *s, const char *bytes)
{
    CHECK(giza_tui_app_input(s->app, s->tui, bytes, strlen(bytes)) == 0);
    CHECK(giza_tui_app_draw(s->app, s->tui) == 0);
    snapshot(s->tui);
}

/* A lone Escape is held by the key parser; the timeout releases it
 * as the Escape key, exactly as the real loop does after 50 ms. */
static void send_escape(session_t *s)
{
    tam_tui_event_t event;

    CHECK(giza_tui_app_input(s->app, s->tui, "\033", 1) == 0);
    CHECK(tam_tui_waiting(s->tui));
    CHECK(tam_tui_timeout(s->tui, &event) == 1);
    CHECK(giza_tui_app_event(s->app, s->tui, &event) == 0);
    CHECK(giza_tui_app_draw(s->app, s->tui) == 0);
    snapshot(s->tui);
}

static session_t tui_open(const char *dir)
{
    session_t s;
    const tam_tui_options_t options = {
        .rows = 24, .cols = 80, .chars = TAM_TUI_CHARS_ASCII
    };
    char errbuf[512] = "";

    s.tui = tam_tui_open(&options);
    CHECK(s.tui != NULL);
    s.app = giza_tui_app_open(dir, "2026-12-31", errbuf, sizeof(errbuf));
    if (s.app == NULL)
        fprintf(stderr, "tui open failed: %s\n", errbuf);
    CHECK(s.app != NULL);
    if (s.tui != NULL && s.app != NULL) {
        giza_tui_app_attach(s.app, s.tui, NULL);
        CHECK(giza_tui_app_draw(s.app, s.tui) == 0);
        snapshot(s.tui);
    }
    return s;
}

/* Hop 1: edit resume note, body ($EDITOR), and priority in --tui. */
static void phase_tui_edits(const char *dir)
{
    session_t s = tui_open(dir);
    char path[1024];
    char *text;

    if (s.app == NULL || s.tui == NULL) return;
    CHECK(screen_has("Draft launch checklist"));

    /* Resume note: r prompts; submit, then Enter opens detail and
     * Escape returns (the test_tui sequence). */
    send(&s, "r");
    CHECK(tam_tui_modal(s.tui) == TAM_TUI_MODAL_PROMPT);
    send(&s, "\013"); /* Ctrl+K: clear the seeded note, else we append */
    send(&s, "Resume cue from tui\r");
    send(&s, "\r");
    CHECK(screen_has("Resume: Resume cue from tui"));
    send_escape(&s);

    /* Body via $EDITOR needs a tty; a script editor rewrites it. */
    {
        tam_tty_t dummy = {0};
        giza_tui_app_attach(s.app, s.tui, &dummy);
    }
    CHECK(setenv("VISUAL",
                 "sh -c 'printf \"Edited in tui body\\n\" > \"$1\"' sh",
                 1) == 0);
    send(&s, "B");
    CHECK(screen_has("body saved"));
    giza_tui_app_attach(s.app, s.tui, NULL);

    /* Clarify: keep state and project, set priority medium, keep
     * the other eight fields with Enter. */
    send(&s, "e");
    CHECK(tam_tui_modal(s.tui) == TAM_TUI_MODAL_PROMPT);
    send(&s, "\r");
    send(&s, "\r");
    send(&s, "\013"); /* Ctrl+K: clear the seeded priority */
    send(&s, "medium\r");
    for (int i = 0; i < 8; i++) send(&s, "\r");

    snprintf(path, sizeof(path), "%s/tasks/t-20261230-0001.md", dir);
    text = read_file(path);
    CHECK(text != NULL && strstr(text, "priority: medium") != NULL);
    free(text);

    giza_tui_app_free(s.app);
    tam_tui_close(s.tui);
}

/* Hop 2: reopen in --gui, verify the TUI edits landed, edit back. */
static void phase_gui_edits(const char *dir)
{
    atom_widget *win = atom_win_offscreen(960, 680, 120);
    char errbuf[512] = "";
    giza_gui_app_t *app;

    CHECK(win != NULL);
    app = giza_gui_app_open(win, dir, "2026-12-31", false,
                            errbuf, sizeof(errbuf));
    if (app == NULL)
        fprintf(stderr, "gui open failed: %s\n", errbuf);
    CHECK(app != NULL);
    if (app == NULL) {
        atom_del(win);
        return;
    }
    CHECK(giza_gui_app_tab(app) == GIZA_TAB_TODAY);
    CHECK(strcmp(giza_gui_app_selected_id(app), "t-20261230-0001") == 0);

    CHECK(giza_gui_app_edit_fields(app, "doing", "harbor", "high",
                                   "", "2027-01-05", "", "",
                                   "Resume cue from gui",
                                   "launch, urgent") == 0);
    CHECK(giza_gui_app_set_body(app, "Edited in gui body\n") == 0);

    giza_gui_app_free(app);
    atom_del(win);
}

/* Hop 3: reopen in --tui; the GUI edits show in detail and disk. */
static void phase_tui_reopen(const char *dir)
{
    session_t s = tui_open(dir);

    if (s.app == NULL || s.tui == NULL) return;
    CHECK(screen_has("Draft launch checklist"));
    send(&s, "\r");
    CHECK(screen_has("Edited in gui body"));
    CHECK(screen_has("t-20261230-0001"));
    send_escape(&s);

    giza_tui_app_free(s.app);
    tam_tui_close(s.tui);
}

int main(void)
{
    char tmpl[] = "/tmp/tam-giza-parity-test.XXXXXX";
    char *dir = mkdtemp(tmpl);

    CHECK(dir != NULL);
    if (dir == NULL) return 1;
    CHECK(atom_init() == 0);
    seed_workspace(dir);

    phase_tui_edits(dir);
    verify_on_disk(dir, "medium", "Resume cue from tui", "2026-12-31",
                   "Edited in tui body");

    phase_gui_edits(dir);
    verify_on_disk(dir, "high", "Resume cue from gui", "2027-01-05",
                   "Edited in gui body");

    phase_tui_reopen(dir);
    verify_on_disk(dir, "high", "Resume cue from gui", "2027-01-05",
                   "Edited in gui body");

    atom_shutdown();
    remove_tree(dir);

    printf("test_parity: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}

