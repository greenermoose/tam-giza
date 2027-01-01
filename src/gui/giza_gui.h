#ifndef GIZA_GUI_H
#define GIZA_GUI_H

/* Window mode (--gui) for tam-giza, built on tam-atom
 * (plans/P03-window-mode.md). Shares src/core/ and
 * src/ui/giza_presenter.{h,c} with --tui so views, actions, and
 * keybindings stay identical across both front ends. */

#include <stdbool.h>
#include <stddef.h>

#include <atom/ui.h>
#include <tam_key.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Run the interactive window on tam-pane / Wayland. `workspace` is
 * the resolved workspace root and `today` a YYYY-MM-DD date (or NULL
 * for the local civil date). Returns a CLI-style exit code. */
int giza_gui_main(const char *workspace, const char *today);

/* ---- Application object (also driven offscreen by tests) ---- */

struct giza_gui_app;
typedef struct giza_gui_app giza_gui_app_t;

/* Attach a tam-giza GUI instance to `win` (either atom_win_add or
 * atom_win_offscreen). Set enable_watch = false in pure unit tests
 * that trigger giza_gui_app_check_external() explicitly. On failure
 * returns NULL and writes a message into errbuf (when non-NULL). */
giza_gui_app_t *giza_gui_app_open(atom_widget *win,
                                  const char *workspace,
                                  const char *today,
                                  bool enable_watch,
                                  char *errbuf, size_t errcap);
void giza_gui_app_free(giza_gui_app_t *app);

/* Feed one key event or action id directly (used by callbacks and
 * offscreen tests). */
bool giza_gui_app_key(giza_gui_app_t *app, const tam_key_event_t *key);
void giza_gui_app_action(giza_gui_app_t *app, const char *id);

/* Check disk for external changes now. Returns:
 *   0  unchanged
 *   1  reloaded cleanly
 *   2  external conflict flagged while editing (dialog preserved)
 *  -1  reload error (status message set) */
int giza_gui_app_check_external(giza_gui_app_t *app);

/* State accessors (for offscreen tests). */
bool giza_gui_app_quit(const giza_gui_app_t *app);
int giza_gui_app_tab(const giza_gui_app_t *app);
bool giza_gui_app_in_detail(const giza_gui_app_t *app);
size_t giza_gui_app_row_count(const giza_gui_app_t *app);
const char *giza_gui_app_selected_id(const giza_gui_app_t *app);
const char *giza_gui_app_status(const giza_gui_app_t *app);
bool giza_gui_app_conflict_pending(const giza_gui_app_t *app);
bool giza_gui_app_modal_open(const giza_gui_app_t *app);
const char *giza_gui_app_search_text(const giza_gui_app_t *app);

/* Test/automation helpers driving the same save/dialog paths. */
int giza_gui_app_capture(giza_gui_app_t *app, const char *title);
int giza_gui_app_edit_fields(giza_gui_app_t *app,
                             const char *state, const char *project,
                             const char *priority, const char *scheduled,
                             const char *due, const char *wait_until,
                             const char *waiting_on, const char *resume,
                             const char *tags);
int giza_gui_app_set_resume(giza_gui_app_t *app, const char *resume);
int giza_gui_app_set_body(giza_gui_app_t *app, const char *body);
void giza_gui_app_answer_conflict(giza_gui_app_t *app, bool save_copy);
/* Answer the pending cancel-task confirmation (no-op when none). */
void giza_gui_app_answer_cancel(giza_gui_app_t *app, bool accepted);
/* Submit a find-bar search exactly as on_find_done does; text==NULL
 * is the cancel case (tab and search text unchanged). */
void giza_gui_app_search(giza_gui_app_t *app, const char *text);
/* Close the open modal dialog as its Cancel button does, so tests
 * can drive the not-accepted finish paths (no-op when none open). */
void giza_gui_app_cancel_modal(giza_gui_app_t *app);

#ifdef __cplusplus
}
#endif

#endif /* GIZA_GUI_H */
