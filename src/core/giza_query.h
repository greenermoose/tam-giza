#ifndef GIZA_QUERY_H
#define GIZA_QUERY_H

/* Pure query engine over GizaWorkspace (arch/data-model.md).
 *
 * Views are derived from records; nothing here writes or allocates a
 * workspace. Depends only on giza_model.h and libtam (calendar math). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "giza_model.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    GIZA_VIEW_INBOX = 0,
    GIZA_VIEW_TODAY,
    GIZA_VIEW_NEXT,
    GIZA_VIEW_WAITING,
    GIZA_VIEW_STALE,
    GIZA_VIEW_SEARCH,
    GIZA_VIEW_ALL
} giza_view_t;

/* Bitmask explaining why a task is effectively waiting. */
typedef enum {
    GIZA_WAIT_NONE        = 0,
    GIZA_WAIT_STATE       = 1 << 0, /* explicit state == waiting */
    GIZA_WAIT_DATE        = 1 << 1, /* wait_until > today */
    GIZA_WAIT_BLOCKED     = 1 << 2, /* >= 1 open predecessor in blocked_by */
    GIZA_WAIT_BROKEN_LINK = 1 << 3  /* >= 1 missing ID in blocked_by */
} giza_wait_reason_t;

typedef struct giza_wait_info {
    unsigned        reasons;          /* bitmask of giza_wait_reason_t */
    giza_str_list_t open_blockers;    /* IDs of open predecessor tasks */
    giza_str_list_t missing_blockers; /* IDs not found in workspace */
} giza_wait_info_t;

typedef struct giza_task_row {
    const giza_task_t    *task;   /* borrowed from workspace */
    const giza_project_t *project;/* borrowed, or NULL */
    int64_t               age_days;/* max(0, today - updated_at date), or -1 */
    bool                  overdue;/* open && due != NULL && due < today */
    bool                  due_today;/* open && due != NULL && due == today */
    bool                  stale;  /* open && stale_days > 0 && age > stale_days */
    giza_wait_info_t      wait;
} giza_task_row_t;

typedef struct giza_query_result {
    giza_task_row_t *items;
    size_t           len;
    size_t           cap;
} giza_query_result_t;

typedef struct giza_query_filter {
    const char *today;          /* required YYYY-MM-DD */
    const char *project_ref;    /* optional project id or slug */
    const char *milestone_id;   /* optional exact milestone ID */
    const char *tag;            /* optional exact tag (case-insensitive) */
    bool        has_state;
    giza_task_state_t state;    /* optional explicit state filter */
    const char *search;         /* optional ASCII case-insensitive substring */
    int         stale_days;     /* < 0 => use ws->stale_days; 0 => disable */
    bool        include_closed; /* applies to SEARCH and ALL */
} giza_query_filter_t;

typedef struct giza_wip_status {
    size_t count;
    int    limit;               /* 0 = disabled */
    bool   exceeded;            /* limit > 0 && count > (size_t)limit */
} giza_wip_status_t;

typedef struct giza_project_row {
    const giza_project_t *project;
    size_t                open_count;
    size_t                doing_count;
    size_t                next_count;
    size_t                waiting_count;
    size_t                done_count;
    size_t                stale_count;
    giza_wip_status_t     wip;
} giza_project_row_t;

typedef struct giza_project_list {
    giza_project_row_t *items;
    size_t              len;
    size_t              cap;
} giza_project_list_t;

typedef enum {
    GIZA_ISSUE_STRAY_TMP = 0,
    GIZA_ISSUE_READ_ONLY_FORMAT,
    GIZA_ISSUE_WARNING,
    GIZA_ISSUE_CYCLE,
    GIZA_ISSUE_BROKEN_BLOCKER,
    GIZA_ISSUE_BROKEN_PROJECT,
    GIZA_ISSUE_BROKEN_MILESTONE,
    GIZA_ISSUE_ARCHIVED_OPEN
} giza_issue_kind_t;

typedef struct giza_check_issue {
    giza_issue_kind_t kind;
    char             *subject;  /* file path or task/project ID */
    char             *detail;   /* human-readable explanation */
} giza_check_issue_t;

typedef struct giza_check_report {
    giza_check_issue_t *issues;
    size_t              issues_len;
    size_t              issues_cap;
    giza_wip_status_t   overall_wip;
    giza_project_list_t projects; /* for per-project WIP warnings */
} giza_check_report_t;

const char *giza_view_to_str(giza_view_t view);
bool giza_view_from_str(const char *s, giza_view_t *out);
const char *giza_issue_kind_to_str(giza_issue_kind_t kind);
const char *giza_wait_reasons_to_str(unsigned reasons);

/* Date and state helpers. */
bool giza_task_is_open(const giza_task_t *task);
giza_err_t giza_today_local(char buf[11]);
giza_err_t giza_workspace_next_task_id(const giza_workspace_t *ws,
                                       const char *date_ymd, char buf[32]);
giza_err_t giza_workspace_next_milestone_id(const giza_workspace_t *ws,
                                            const char *date_ymd,
                                            char buf[32]);
const giza_project_t *giza_workspace_resolve_project_const(
    const giza_workspace_t *ws, const char *ref);

/* Single-task derived status. */
giza_err_t giza_task_eval_wait(const giza_workspace_t *ws,
                               const giza_task_t *task, const char *today,
                               giza_wait_info_t *out);
void giza_wait_info_free(giza_wait_info_t *info);
giza_err_t giza_query_eval_task(const giza_workspace_t *ws,
                                const giza_task_t *task, const char *today,
                                int stale_days, giza_task_row_t *out);
void giza_task_row_free(giza_task_row_t *row);
giza_err_t giza_find_unblocked_by(const giza_workspace_t *ws,
                                  const char *completed_id, const char *today,
                                  giza_str_list_t *out_ids);

/* Queries. */
giza_err_t giza_query_tasks(const giza_workspace_t *ws, giza_view_t view,
                            const giza_query_filter_t *filter,
                            giza_query_result_t *out);
void giza_query_result_free(giza_query_result_t *res);
giza_err_t giza_query_projects(const giza_workspace_t *ws, const char *today,
                               int stale_days, giza_project_list_t *out);
void giza_project_list_free(giza_project_list_t *list);
giza_wip_status_t giza_query_wip(const giza_workspace_t *ws);

/* Recurrence (0.3.0; arch/data-model.md "Recurrence").

 * giza_repeat_next computes the successor's scheduled/due dates for a
 * task completed on completed_date (YYYY-MM-DD). Each output is a
 * YYYY-MM-DD string, or "" when the task has no such date. Returns
 * GIZA_ERR_INVALID when the task has no repeat rule or no anchor date
 * (scheduled, else due). */
giza_err_t giza_repeat_next(const giza_task_t *task,
                            const char *completed_date,
                            char scheduled_out[11], char due_out[11]);

/* Reset repeat_anchor from the task's current anchor date (scheduled,
 * else due); clears it when the task carries no repeat rule. Callers
 * invoke this when a rule is created or scheduled/due is edited, never
 * when spawning a successor (which copies the anchor verbatim). */
giza_err_t giza_task_refresh_repeat_anchor(giza_task_t *task);

/* Complete a task, spawning its recurrence successor when the task was
 * open, is done (not cancelled), and carries a repeat rule. On success
 * successor_id (when non-NULL) holds the new task's ID, or "" when no
 * successor was spawned; completing an already-closed task never spawns
 * a second successor, but an already-done recurring task whose successor
 * is missing (a failed earlier save) spawns it now, dated from the
 * retry's today. The successor is added to ws (unsaved; caller
 * saves it) and ws->tasks may reallocate, so re-find *task by ID after
 * this call. Returns GIZA_ERR_INVALID without mutating *task when a
 * recurring task has no anchor date. */
giza_err_t giza_task_complete_with_recurrence(giza_workspace_t *ws,
                                              giza_task_t *task,
                                              const char *now_utc,
                                              const char *today,
                                              char successor_id[32]);

/* Milestone progress (0.3.0). Derived over tasks naming the milestone:
 * explicit completions are done tasks; scope growth is tasks created
 * after baseline_date. slip_days is target - baseline in days (only
 * when both dates are present); overdue is an open milestone whose
 * target_date is before today. */
typedef struct giza_milestone_row {
    const giza_milestone_t  *milestone;
    const giza_project_t    *project;   /* borrowed, or NULL */
    size_t                   total_count;
    size_t                   open_count;
    size_t                   done_count;
    size_t                   cancelled_count;
    size_t                   baseline_count; /* created on/before baseline */
    size_t                   growth_count;   /* created after baseline */
    bool                     has_slip;
    int64_t                  slip_days;
    bool                     overdue;
} giza_milestone_row_t;

typedef struct giza_milestone_list {
    giza_milestone_row_t *items;
    size_t                len;
    size_t                cap;
} giza_milestone_list_t;

giza_err_t giza_query_milestones(const giza_workspace_t *ws,
                                 const char *today,
                                 giza_milestone_list_t *out);
void giza_milestone_list_free(giza_milestone_list_t *list);

/* Time tracking (0.3.1; arch/data-model.md "Time entries").
 *
 * giza_time_start / giza_time_add create an entry (running when end is
 * empty); at most one entry may run at a time (GIZA_ERR_INVALID while
 * one runs). task_id/project_id may be NULL or "" for none, and must
 * name existing records otherwise (GIZA_ERR_NOT_FOUND). New entries
 * are added to ws unsaved (caller saves the month). Entry pointers
 * expire on array growth. */

giza_err_t giza_workspace_next_time_id(const giza_workspace_t *ws,
                                       const char *date_ymd, char buf[32]);

giza_time_entry_t *giza_time_running(giza_workspace_t *ws);
const giza_time_entry_t *giza_time_running_const(const giza_workspace_t *ws);

giza_err_t giza_time_start(giza_workspace_t *ws, const char *task_id,
                           const char *project_id, const char *now_utc,
                           bool billable, const char *note,
                           giza_time_entry_t **out);
giza_err_t giza_time_add(giza_workspace_t *ws, const char *task_id,
                         const char *project_id, const char *start,
                         const char *end, bool billable, const char *note,
                         giza_time_entry_t **out);
giza_err_t giza_time_stop(giza_workspace_t *ws, const char *entry_id,
                          const char *now_utc, giza_time_entry_t **out);

/* Correction fields: NULL keeps the current value; "" for task_id or
 * project_id clears it; billable -1 keeps, otherwise 0/1 sets. A
 * correction bumps revision and never clears exported_at. */
typedef struct giza_time_correction {
    const char *start;
    const char *end;
    const char *task_id;
    const char *project_id;
    int         billable;
    const char *note;
} giza_time_correction_t;

giza_err_t giza_time_correct(giza_workspace_t *ws, const char *entry_id,
                             const giza_time_correction_t *corr);

/* Seconds from start to end (to now_utc while running); -1 when the
 * timestamps are invalid or end precedes start. */
int64_t giza_time_entry_seconds(const giza_time_entry_t *te,
                                const char *now_utc);
void giza_time_format_duration(int64_t seconds, char *buf, size_t cap);

/* Bookkeeping export (contract version 1). Selection holds borrowed
 * pointers to stopped entries whose start date is in [from, to]
 * (either bound may be NULL), sorted by (start, id). Builders render
 * the selection with receipt_ts as exported_at; they do not mutate
 * entries (the caller stamps exported_at and saves). */
giza_err_t giza_time_export_select(const giza_workspace_t *ws,
                                   const char *from_ymd,
                                   const char *to_ymd,
                                   const giza_time_entry_t ***out,
                                   size_t *out_len);
void giza_time_export_selection_free(const giza_time_entry_t **sel);
giza_err_t giza_time_export_csv(const giza_time_entry_t **sel, size_t len,
                                const char *receipt_ts, char **out);
giza_err_t giza_time_export_json(const giza_time_entry_t **sel, size_t len,
                                 const char *receipt_ts, char **out);

/* Workspace integrity check. */
giza_err_t giza_workspace_check(const giza_workspace_t *ws, const char *today,
                                giza_check_report_t *out);
void giza_check_report_free(giza_check_report_t *report);

#ifdef __cplusplus
}
#endif

#endif /* GIZA_QUERY_H */
