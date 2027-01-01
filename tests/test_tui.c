/* Headless --tui tests (plans/P06-tui.md): the app runs on an
 * in-memory libtam-tui screen (no tty), keys are fed as terminal
 * bytes, and assertions read back the drawn cells and the files on
 * disk. Covers views, detail, capture, clarify, resume note, done
 * unblocking, search, projects filter, cancel confirm, external-edit
 * conflict, stale, tiny screens, and quit. */

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <tam.h>
#include <tam_tui.h>

#include "giza_format.h"
#include "giza_model.h"
#include "giza_query.h"
#include "giza_store.h"
#include "giza_tui.h"

static int failures;
static int checks;

#define CHECK(cond)                                                     \
    do {                                                                \
        checks++;                                                       \
        if (!(cond)) {                                                  \
            failures++;                                                 \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__,     \
                    #cond);                                             \
        }                                                               \
    } while (0)

#define MAX_ROWS 64
#define ROW_TEXT 320

static char screen_text[MAX_ROWS][ROW_TEXT];
static int screen_rows;
static int screen_cols;

static void snapshot(const tam_tui_t *tui)
{
    tam_tui_rect_t screen = tam_tui_screen(tui);
    screen_rows = screen.rows;
    screen_cols = screen.cols;
    if (screen_rows > MAX_ROWS) screen_rows = MAX_ROWS;
    for (int y = 0; y < screen_rows; y++) {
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

static bool find_text(const char *text)
{
    for (int y = 0; y < screen_rows; y++)
        if (strstr(screen_text[y], text) != NULL) return true;
    return false;
}

static void dump_screen(void)
{
    for (int y = 0; y < screen_rows; y++)
        fprintf(stderr, "%3d|%s|\n", y, screen_text[y]);
}

#define CHECK_FIND(text)                                                \
    do {                                                                \
        checks++;                                                       \
        if (!find_text(text)) {                                         \
            failures++;                                                 \
            fprintf(stderr, "FAIL %s:%d: not on screen: %s\n",          \
                    __FILE__, __LINE__, text);                          \
            dump_screen();                                              \
        }                                                               \
    } while (0)

#define CHECK_ABSENT(text)                                              \
    do {                                                                \
        checks++;                                                       \
        if (find_text(text)) {                                          \
            failures++;                                                 \
            fprintf(stderr, "FAIL %s:%d: on screen, want absent: %s\n", \
                    __FILE__, __LINE__, text);                          \
            dump_screen();                                              \
        }                                                               \
    } while (0)

static void write_file(const char *dir, const char *rel, const char *text)
{
    char path[1024];
    FILE *fp;

    snprintf(path, sizeof(path), "%s/%s", dir, rel);
    fp = fopen(path, "w");
    if (fp == NULL) {
        failures++;
        fprintf(stderr, "FAIL: cannot write %s\n", path);
        return;
    }
    fputs(text, fp);
    fclose(fp);
}

static const char *const PROJECT =
    "format: 1\n"
    "id: p-20261230-001\n"
    "slug: harbor-roasters\n"
    "name: Harbor Roasters Website Refresh\n"
    "status: active\n"
    "client: Harbor Roasters\n"
    "created_at: 2026-12-30T14:00:00Z\n"
    "updated_at: 2026-12-30T14:00:00Z\n"
    "---\n"
    "Client contact: Sam.\n";

static const char *const RECEIPTS =
    "format: 1\n"
    "id: t-20261230-0001\n"
    "title: File the harbour receipts\n"
    "state: inbox\n"
    "created_at: 2026-12-30T09:00:00Z\n"
    "updated_at: 2026-12-30T09:00:00Z\n"
    "---\n"
    "Paperwork.\n";

static const char *const RECEIPTS_V2 =
    "format: 1\n"
    "id: t-20261230-0001\n"
    "title: File the harbour receipts v2\n"
    "state: inbox\n"
    "created_at: 2026-12-30T09:00:00Z\n"
    "updated_at: 2026-12-30T09:00:00Z\n"
    "---\n"
    "Paperwork, revised.\n";

static const char *const QUOTE =
    "format: 1\n"
    "id: t-20261230-0002\n"
    "title: Send revised quote to Harbor Roasters\n"
    "state: next\n"
    "project: p-20261230-001\n"
    "priority: high\n"
    "due: 2026-12-31\n"
    "created_at: 2026-12-30T14:10:00Z\n"
    "updated_at: 2026-12-30T15:42:00Z\n"
    "---\n"
    "Spoke with Sam on Tuesday.\n";

static const char *const SHIP =
    "format: 1\n"
    "id: t-20261230-0003\n"
    "title: Ship the order form\n"
    "state: next\n"
    "project: p-20261230-001\n"
    "due: 2027-01-06\n"
    "blocked_by: t-20261230-0002\n"
    "created_at: 2026-12-30T16:00:00Z\n"
    "updated_at: 2026-12-30T16:00:00Z\n"
    "---\n"
    "After the quote goes out.\n";

static const char *const CHASE =
    "format: 1\n"
    "id: t-20261230-0004\n"
    "title: Chase the signed quote\n"
    "state: waiting\n"
    "project: p-20261230-001\n"
    "due: 2027-01-05\n"
    "wait_until: 2027-01-02\n"
    "waiting_on: Sam to confirm delivery dates\n"
    "created_at: 2026-12-30T17:00:00Z\n"
    "updated_at: 2026-12-30T17:00:00Z\n"
    "---\n";

static const char *const TIDY =
    "format: 1\n"
    "id: t-20261230-0005\n"
    "title: Tidy the studio shelves\n"
    "state: next\n"
    "created_at: 2026-12-01T09:00:00Z\n"
    "updated_at: 2026-12-01T09:00:00Z\n"
    "---\n";

static void make_workspace(char *dir, size_t cap)
{
    char tmpl[] = "/tmp/tam-giza-tui-test-XXXXXX";
    giza_workspace_t ws;

    snprintf(dir, cap, "%s", mkdtemp(tmpl));
    CHECK(giza_workspace_create(dir, &ws) == GIZA_OK);
    giza_workspace_free(&ws);
    write_file(dir, "projects/p-20261230-001.md", PROJECT);
    write_file(dir, "tasks/t-20261230-0001.md", RECEIPTS);
    write_file(dir, "tasks/t-20261230-0002.md", QUOTE);
    write_file(dir, "tasks/t-20261230-0003.md", SHIP);
    write_file(dir, "tasks/t-20261230-0004.md", CHASE);
    write_file(dir, "tasks/t-20261230-0005.md", TIDY);
}

static void rm_rf(const char *path)
{
    struct stat st;
    DIR *dir;
    struct dirent *entry;

    if (stat(path, &st) != 0) return;
    if (!S_ISDIR(st.st_mode)) {
        unlink(path);
        return;
    }
    dir = opendir(path);
    if (dir != NULL) {
        while ((entry = readdir(dir)) != NULL) {
            char child[1024];
            if (strcmp(entry->d_name, ".") == 0 ||
                strcmp(entry->d_name, "..") == 0)
                continue;
            snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
            rm_rf(child);
        }
        closedir(dir);
    }
    rmdir(path);
}

static bool dir_has_conflict_copy(const char *dir)
{
    char tasks[1024];
    DIR *dp;
    struct dirent *entry;
    bool found = false;

    snprintf(tasks, sizeof(tasks), "%s/tasks", dir);
    dp = opendir(tasks);
    if (dp == NULL) return false;
    while ((entry = readdir(dp)) != NULL) {
        if (strstr(entry->d_name, ".conflict-") != NULL) found = true;
    }
    closedir(dp);
    return found;
}

/* Rescan the workspace from disk and find a task by title. */
static giza_task_state_t disk_state_by_title(const char *dir,
                                             const char *title)
{
    giza_workspace_t ws;
    giza_parse_err_t perr;
    giza_task_state_t state = GIZA_TASK_INBOX;
    bool found = false;

    giza_workspace_init(&ws);
    memset(&perr, 0, sizeof(perr));
    if (giza_workspace_load(dir, &ws, &perr) != GIZA_OK) {
        giza_workspace_free(&ws);
        return (giza_task_state_t)-1;
    }
    for (size_t i = 0; i < ws.tasks_len; i++) {
        if (ws.tasks[i].title != NULL &&
            strcmp(ws.tasks[i].title, title) == 0) {
            state = ws.tasks[i].state;
            found = true;
        }
    }
    giza_workspace_free(&ws);
    return found ? state : (giza_task_state_t)-1;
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

static void enter_n(session_t *s, int count)
{
    for (int i = 0; i < count; i++) send(s, "\r");
}

int main(void)
{
    char dir[256];
    char errbuf[512] = "";
    session_t s;
    const tam_tui_options_t options = {
        .rows = 24, .cols = 80, .chars = TAM_TUI_CHARS_ASCII
    };

    make_workspace(dir, sizeof(dir));
    s.tui = tam_tui_open(&options);
    CHECK(s.tui != NULL);
    s.app = giza_tui_app_open(dir, "2026-12-31", errbuf, sizeof(errbuf));
    if (s.app == NULL)
        fprintf(stderr, "app open failed: %s\n", errbuf);
    CHECK(s.app != NULL);
    if (s.tui == NULL || s.app == NULL) return 1;
    giza_tui_app_attach(s.app, s.tui, NULL);
    CHECK(giza_tui_app_draw(s.app, s.tui) == 0);
    snapshot(s.tui);
    CHECK(screen_cols == 80);

    /* Today is the default view; the due-today quote is selected.
     * Long titles truncate with ~ at 80 columns, as in a pager. */
    CHECK_FIND("Send revised quote to Harbor");
    CHECK_FIND("harbor-roast");
    CHECK_FIND("Waiting");
    CHECK_FIND("Projects");

    /* Inbox by Alt+1, back to Today by Alt+2. */
    send(&s, "\0331");
    CHECK_FIND("File the harbour receipts");
    CHECK_ABSENT("Send revised quote");
    send(&s, "\0332");
    CHECK_FIND("Send revised quote to Harbor");

    tam_tty_t dummy = {0};
    giza_tui_app_attach(s.app, s.tui, &dummy);
    CHECK(setenv("VISUAL", "sh -c 'echo partial > \"$1\"; exit 1' sh", 1) == 0);
    send(&s, "B");
    CHECK_FIND("editor failed");
    CHECK(setenv("VISUAL", "true", 1) == 0);
    send(&s, "B");
    CHECK_FIND("body unchanged");
    giza_tui_app_attach(s.app, s.tui, NULL);

    /* Detail shows the body; Escape returns to the list. */
    send(&s, "\r");
    CHECK_FIND("Spoke with Sam on Tuesday");
    CHECK_FIND("t-20261230-0002");
    send_escape(&s);
    CHECK_FIND("Send revised quote to Harbor");
    CHECK_ABSENT("Spoke with Sam on Tuesday");

    /* Capture: Ctrl+N, title, Enter. It lands in the inbox. */
    send(&s, "\016");
    CHECK(tam_tui_modal(s.tui) == TAM_TUI_MODAL_PROMPT);
    send(&s, "Renew the harbour insurance");
    send(&s, "\r");
    CHECK(disk_state_by_title(dir, "Renew the harbour insurance") ==
          GIZA_TASK_INBOX);
    send(&s, "\0331");
    CHECK_FIND("Renew the harbour insurance");

    /* Clarify: End selects the newest inbox task; e walks the
     * prompts. Ctrl+K clears the seeded state, then type next and
     * keep every other field with Enter. */
    send(&s, "\033[F");
    send(&s, "e");
    CHECK(tam_tui_modal(s.tui) == TAM_TUI_MODAL_PROMPT);
    send(&s, "\013"); /* Ctrl+K: clear the line */
    send(&s, "next\r");
    enter_n(&s, 10); /* project..tags, then milestone and repeat */
    CHECK(disk_state_by_title(dir, "Renew the harbour insurance") ==
          GIZA_TASK_NEXT);
    send(&s, "\0333");
    CHECK_FIND("Renew the harbour insurance");

    /* Resume note on the last Next row. */
    send(&s, "\033[F");
    send(&s, "r");
    send(&s, "Ring insurer Monday\r");
    send(&s, "\r");
    CHECK_FIND("Resume: Ring insurer Monday");
    send_escape(&s);

    /* Completing the blocker unblocks the dependent task. */
    send(&s, "\0332");
    send(&s, "\033[H");
    send(&s, "d");
    send(&s, "\0334");
    CHECK_FIND("Chase the signed quote");
    CHECK_ABSENT("Ship the order form");
    send(&s, "\0333");
    CHECK_FIND("Ship the order form");
    CHECK(disk_state_by_title(
              dir, "Send revised quote to Harbor Roasters") ==
          GIZA_TASK_DONE);

    /* Search: Ctrl+F, case-insensitive substring. */
    send(&s, "\006");
    send(&s, "harbour\r");
    CHECK_FIND("File the harbour receipts");
    CHECK_FIND("Renew the harbour insurance");

    /* Projects: filter by Enter, clear by Escape. */
    send(&s, "\0335");
    CHECK_FIND("harbor-roasters");
    send(&s, "\r");
    CHECK_FIND("showing project harbor-roasters");
    send_escape(&s);
    CHECK_FIND("project filter cleared");

    /* Cancel task asks first: n keeps it, y cancels it. */
    send(&s, "\0333");
    send(&s, "\033[H");
    send(&s, "x");
    CHECK(tam_tui_modal(s.tui) == TAM_TUI_MODAL_CONFIRM);
    send(&s, "n");
    CHECK_FIND("Ship the order form");
    send(&s, "x");
    send(&s, "y");
    CHECK_ABSENT("Ship the order form");
    CHECK(disk_state_by_title(dir, "Ship the order form") ==
          GIZA_TASK_CANCELLED);

    /* Stale view holds the untouched task (age 30 > 14). */
    send(&s, "\0336");
    CHECK_FIND("Tidy the studio shelves");

    /* External edit while the inbox task is open: the next save
     * conflicts, and Yes saves a conflict copy and reloads. */
    write_file(dir, "tasks/t-20261230-0001.md", RECEIPTS_V2);
    send(&s, "\0331");
    send(&s, "\033[H");
    send(&s, "r");
    send(&s, "Tuesday\r");
    CHECK(tam_tui_modal(s.tui) == TAM_TUI_MODAL_CONFIRM);
    CHECK(giza_tui_app_draw(s.app, s.tui) == 0);
    snapshot(s.tui);
    CHECK_FIND("conflict copy and reload");
    /* Make the sidecar directory unavailable until the retry. */
    char tasks[1024], backup[1024];
    snprintf(tasks, sizeof(tasks), "%s/tasks", dir);
    snprintf(backup, sizeof(backup), "%s/backup", dir);
    CHECK(rename(tasks, backup) == 0);
    write_file(dir, "tasks", "blocked");
    send(&s, "y");
    CHECK_FIND("conflict copy failed");
    CHECK(unlink(tasks) == 0);
    CHECK(rename(backup, tasks) == 0);
    send(&s, "r");
    CHECK_FIND("Tuesday");
    send(&s, "\r");
    CHECK(tam_tui_modal(s.tui) == TAM_TUI_MODAL_CONFIRM);
    send(&s, "y");
    CHECK(dir_has_conflict_copy(dir));
    CHECK_FIND("File the harbour receipts v2");

    /* Tiny screen still draws the active tab. */
    send(&s, "\0336");
    CHECK(tam_tui_resize(s.tui, 10, 30) == 0);
    CHECK(giza_tui_app_draw(s.app, s.tui) == 0);
    snapshot(s.tui);
    CHECK_FIND("Stale");
    CHECK(tam_tui_resize(s.tui, 24, 80) == 0);

    /* Guide and the commands menu open over the list and over a
     * prompt, and close back to what was in front. */
    send(&s, "g");
    CHECK(tam_tui_modal(s.tui) == TAM_TUI_MODAL_HELP);
    send(&s, "g");
    CHECK(tam_tui_modal(s.tui) == TAM_TUI_MODAL_NONE);
    send(&s, "\005"); /* Ctrl+E */
    CHECK(tam_tui_modal(s.tui) == TAM_TUI_MODAL_MENU);
    send_escape(&s);
    CHECK(tam_tui_modal(s.tui) == TAM_TUI_MODAL_NONE);
    send(&s, "\016"); /* Ctrl+N: capture prompt */
    CHECK(tam_tui_modal(s.tui) == TAM_TUI_MODAL_PROMPT);
    send(&s, "\007"); /* Ctrl+G over the prompt */
    CHECK(tam_tui_modal(s.tui) == TAM_TUI_MODAL_HELP);
    send(&s, "g");
    CHECK(tam_tui_modal(s.tui) == TAM_TUI_MODAL_PROMPT);
    send_escape(&s);
    CHECK(tam_tui_modal(s.tui) == TAM_TUI_MODAL_NONE);

    /* Quit. */
    CHECK(!giza_tui_app_quit(s.app));
    send(&s, "q");
    CHECK(giza_tui_app_quit(s.app));

    giza_tui_app_free(s.app);
    tam_tui_close(s.tui);
    rm_rf(dir);

    printf("test_tui: %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}

