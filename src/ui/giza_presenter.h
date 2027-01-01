#ifndef GIZA_PRESENTER_H
#define GIZA_PRESENTER_H

/* Shared front-end presenter and action definitions for tam-giza.
 *
 * Keeps tab order, key action tables, row formatting, detail layout,
 * advisory WIP warnings, and clarify/edit validation identical between
 * --tui (libtam-tui) and --gui (tam-atom). Knows nothing about any
 * screen, terminal, or window toolkit. */

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#include <tam_tui.h>

#include "giza_model.h"
#include "giza_query.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GIZA_TAB_COUNT    7
#define GIZA_TAB_INBOX    0
#define GIZA_TAB_TODAY    1
#define GIZA_TAB_NEXT     2
#define GIZA_TAB_WAITING  3
#define GIZA_TAB_PROJECTS 4
#define GIZA_TAB_STALE    5
#define GIZA_TAB_SEARCH   6

extern const char *const GIZA_TAB_NAMES[GIZA_TAB_COUNT];

/* Semantic ink role mapped to libtam-tui roles or tam-atom styles. */
typedef enum {
    GIZA_UI_ROLE_NORMAL = 0,
    GIZA_UI_ROLE_TITLE,
    GIZA_UI_ROLE_DIM,
    GIZA_UI_ROLE_ACCENT,
    GIZA_UI_ROLE_WARNING
} giza_ui_role_t;

/* Map a tab index (other than GIZA_TAB_PROJECTS) to its core query view. */
giza_view_t giza_ui_view_for_tab(int tab);

/* Build the shared tam-giza key action table (context "default").
 * errbuf receives the first user key-file error, if any. */
tam_tui_actions_t *giza_ui_build_actions(char *errbuf, size_t errcap);

/* Print the effective bindings ("view<TAB>key<TAB>id<TAB>title"). */
int giza_ui_print_binds(FILE *out);

/* Structured detail lines for a task, shared by --tui and --gui. */
typedef struct giza_ui_detail_lines {
    char          **lines;
    giza_ui_role_t *roles;
    size_t          len;
} giza_ui_detail_lines_t;

void giza_ui_detail_free(giza_ui_detail_lines_t *out);
void giza_ui_detail_build(const giza_workspace_t *ws,
                          const giza_task_row_t *row,
                          const char *today,
                          giza_ui_detail_lines_t *out);

/* Write an advisory WIP warning into buf when the workspace or project
 * limit is exceeded. Returns true when a warning was written. */
bool giza_ui_wip_warning(const giza_workspace_t *ws,
                         const giza_project_t *project,
                         char *buf, size_t cap);

/* Format the 5 task columns or 6 project columns identically for both
 * front ends and return the row's semantic role. */
void giza_ui_task_cells(const giza_task_row_t *row,
                        char cells[5][192],
                        giza_ui_role_t *role_out);
void giza_ui_project_cells(const giza_project_row_t *row,
                           char cells[6][192],
                           giza_ui_role_t *role_out);

/* Owning project lookup (NULL if unset or missing). */
giza_project_t *giza_ui_task_project(giza_workspace_t *ws,
                                     const giza_task_t *task);

/* Check whether a task can be edited; on false writes a message to errbuf. */
bool giza_ui_task_editable(const giza_task_t *task, const char *what,
                           char *errbuf, size_t errcap);

/* Join a task's tags as "alpha, beta" (or ""). Caller frees. */
char *giza_ui_join_tags(const giza_task_t *task);

/* Clarify/edit field set seeded from a task, shared by TUI prompts and
 * the GUI edit modal. */
typedef struct giza_ui_edit_fields {
    char *state;
    char *project;
    char *priority;
    char *scheduled;
    char *due;
    char *wait_until;
    char *waiting_on;
    char *resume;
    char *tags;
    char *milestone;    /* milestone ID, or "" */
    char *repeat;       /* canonical rule text, or "" */
} giza_ui_edit_fields_t;

void giza_ui_edit_free(giza_ui_edit_fields_t *f);
bool giza_ui_edit_seed(const giza_workspace_t *ws,
                       const giza_task_t *task,
                       giza_ui_edit_fields_t *out);

/* Validate all fields before mutating *task. On error writes a
 * user-facing message into errbuf and leaves *task untouched. Does not
 * save to disk (caller saves with conflict handling). Editing a task
 * to done spawns its recurrence successor in ws (see
 * giza_task_complete_with_recurrence); ws->tasks may reallocate, so
 * re-find *task by ID afterwards. */
bool giza_ui_apply_edit(giza_workspace_t *ws, giza_task_t *task,
                        const giza_ui_edit_fields_t *f,
                        char *errbuf, size_t errcap);

/* As giza_ui_apply_edit, plus successor_id (32 bytes, when non-NULL)
 * receives the spawned successor's ID, or "" when none was spawned. */
bool giza_ui_apply_edit_ex(giza_workspace_t *ws, giza_task_t *task,
                           const giza_ui_edit_fields_t *f,
                           char *errbuf, size_t errcap,
                           char successor_id[32]);

#ifdef __cplusplus
}
#endif

#endif /* GIZA_PRESENTER_H */
