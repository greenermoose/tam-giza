#ifndef GIZA_TUI_H
#define GIZA_TUI_H

/* Text mode (--tui) for tam-giza, built on libtam-tui
 * (plans/P06-tui.md). One core with the CLI: every view is a query
 * over the loaded workspace and every save goes through the atomic
 * store with conflict detection. */

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include <tam_tui.h>
#include <tam_tty.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Run the interactive text mode on a real terminal. `workspace` is
 * the resolved workspace root and `today` a YYYY-MM-DD date (or NULL
 * for the local civil date). Returns a CLI-style exit code. */
int giza_tui_main(const char *workspace, const char *today);

/* Print the bindings in effect ("view<TAB>key<TAB>id<TAB>title")
 * for --binds. 0 on success, 1 on failure. */
int giza_tui_print_binds(FILE *out);

/* ---- Application object (also driven headlessly by tests) ---- */

struct giza_tui_app;
typedef struct giza_tui_app giza_tui_app_t;

/* Load the workspace and build the key actions. `today` may be NULL
 * for the local civil date. On failure returns NULL and explains in
 * errbuf (when given). The default view is Today, as in the CLI. */
giza_tui_app_t *giza_tui_app_open(const char *workspace,
                                  const char *today,
                                  char *errbuf, size_t errcap);
void giza_tui_app_free(giza_tui_app_t *app);

/* Bind the app to a screen: records which `tam_tui_t` frames are
 * drawn on and calls tam_tui_use. `tty` is the real terminal behind
 * a tty-backed screen, or NULL for an in-memory one (tests); body
 * editing in $EDITOR needs a real terminal. */
void giza_tui_app_attach(giza_tui_app_t *app, tam_tui_t *tui,
                         tam_tty_t *tty);

/* The actions, for the keys-watch descriptor and reload. */
tam_tui_actions_t *giza_tui_app_actions(giza_tui_app_t *app);
bool giza_tui_app_quit(const giza_tui_app_t *app);

/* Set the status-line message ("" clears it back to the context). */
void giza_tui_app_message(giza_tui_app_t *app, const char *message);

/* Draw one frame. 0 on success, -1 when the write failed. */
int giza_tui_app_draw(giza_tui_app_t *app, tam_tui_t *tui);

/* Feed terminal bytes and handle every event they make. 0 on
 * success (check giza_tui_app_quit), -1 on error. */
int giza_tui_app_input(giza_tui_app_t *app, tam_tui_t *tui,
                       const void *bytes, size_t len);

/* Handle one already-read event (the screen's escape timeout). */
int giza_tui_app_event(giza_tui_app_t *app, tam_tui_t *tui,
                       const tam_tui_event_t *event);

#ifdef __cplusplus
}
#endif

#endif /* GIZA_TUI_H */
