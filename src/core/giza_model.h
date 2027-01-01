#ifndef GIZA_MODEL_H
#define GIZA_MODEL_H

/* tam-giza core data model (arch/data-model.md).
 *
 * Pure C17 entities, invariants, validation, and dependency cycle checks.
 * Depends only on the C17 standard library and libtam; knows nothing about
 * TUI or GUI front ends. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GIZA_FORMAT_VERSION 1
#define GIZA_DEFAULT_WIP_LIMIT 3
#define GIZA_DEFAULT_STALE_DAYS 14

typedef enum {
    GIZA_OK = 0,
    GIZA_ERR_INVALID = -1,
    GIZA_ERR_NOMEM = -2,
    GIZA_ERR_IO = -3,
    GIZA_ERR_PARSE = -4,
    GIZA_ERR_CONFLICT = -5,
    GIZA_ERR_CYCLE = -6,
    GIZA_ERR_DUPLICATE = -7,
    GIZA_ERR_NOT_FOUND = -8,
    GIZA_ERR_UNSUPPORTED_FORMAT = -9
} giza_err_t;

const char *giza_err_str(giza_err_t err);

typedef enum {
    GIZA_PROJECT_ACTIVE = 0,
    GIZA_PROJECT_PAUSED,
    GIZA_PROJECT_DONE,
    GIZA_PROJECT_ARCHIVED
} giza_project_status_t;

typedef enum {
    GIZA_TASK_INBOX = 0,
    GIZA_TASK_NEXT,
    GIZA_TASK_DOING,
    GIZA_TASK_WAITING,
    GIZA_TASK_SOMEDAY,
    GIZA_TASK_DONE,
    GIZA_TASK_CANCELLED
} giza_task_state_t;

typedef enum {
    GIZA_PRIORITY_NONE = 0,
    GIZA_PRIORITY_LOW,
    GIZA_PRIORITY_MEDIUM,
    GIZA_PRIORITY_HIGH
} giza_priority_t;

typedef enum {
    GIZA_VISIBILITY_PRIVATE = 0,
    GIZA_VISIBILITY_CLIENT
} giza_visibility_t;

/* Milestone status (0.3.0). */
typedef enum {
    GIZA_MILESTONE_OPEN = 0,
    GIZA_MILESTONE_DONE,
    GIZA_MILESTONE_DROPPED
} giza_milestone_status_t;

/* Task recurrence rule (0.3.0; arch/data-model.md "Recurrence").
 * Serialized as "<mode> <count><unit>", e.g. "fixed 1mo". */
typedef enum {
    GIZA_REPEAT_NONE = 0,
    GIZA_REPEAT_FIXED,
    GIZA_REPEAT_AFTER_DONE
} giza_repeat_mode_t;

typedef struct giza_repeat {
    giza_repeat_mode_t mode;  /* GIZA_REPEAT_NONE = one-off */
    int                count; /* positive when mode != NONE */
    char               unit;  /* 'd' days, 'w' weeks, 'm' months */
} giza_repeat_t;

bool giza_repeat_from_str(const char *s, giza_repeat_t *out);
/* Writes the canonical rule into buf; returns buf length or -1. */
int giza_repeat_to_str(const giza_repeat_t *repeat, char *buf, size_t cap);

const char *giza_project_status_to_str(giza_project_status_t status);
bool giza_project_status_from_str(const char *s, giza_project_status_t *out);

const char *giza_task_state_to_str(giza_task_state_t state);
bool giza_task_state_from_str(const char *s, giza_task_state_t *out);

const char *giza_priority_to_str(giza_priority_t prio);
bool giza_priority_from_str(const char *s, giza_priority_t *out);

const char *giza_visibility_to_str(giza_visibility_t vis);
bool giza_visibility_from_str(const char *s, giza_visibility_t *out);

const char *giza_milestone_status_to_str(giza_milestone_status_t status);
bool giza_milestone_status_from_str(const char *s, giza_milestone_status_t *out);

/* Key-value list preserving unknown header fields verbatim in order. */
typedef struct giza_kv {
    char *key;
    char *value;
} giza_kv_t;

typedef struct giza_kv_list {
    giza_kv_t *items;
    size_t     len;
    size_t     cap;
} giza_kv_list_t;

void giza_kv_list_free(giza_kv_list_t *list);
giza_err_t giza_kv_list_push(giza_kv_list_t *list,
                             const char *key, size_t key_len,
                             const char *val, size_t val_len);

/* Ordered list of heap-allocated NUL-terminated strings. */
typedef struct giza_str_list {
    char  **items;
    size_t  len;
    size_t  cap;
} giza_str_list_t;

void giza_str_list_free(giza_str_list_t *list);
giza_err_t giza_str_list_push(giza_str_list_t *list,
                              const char *s, size_t len);
bool giza_str_list_contains(const giza_str_list_t *list, const char *s);
bool giza_str_list_remove(giza_str_list_t *list, const char *s);

/* GizaProject (arch/data-model.md). All strings are owned by the struct. */
typedef struct giza_project {
    int                   format_version;
    char                 *id;
    char                 *slug;
    char                 *name;
    giza_project_status_t status;
    char                 *client;       /* reserved for PH04 */
    int                   wip_limit;    /* -1 = use workspace default */
    char                 *created_at;
    char                 *updated_at;
    giza_kv_list_t        unknown_fields;
    char                 *notes;        /* freeform Markdown body */
    size_t                notes_len;

    /* Storage metadata (not serialized). */
    char                 *file_path;
    uint64_t              disk_hash;
    time_t                mtime;
    bool                  dirty;
    bool                  conflicted;
    bool                  read_only;    /* true if format_version > supported */
} giza_project_t;

/* GizaTask (arch/data-model.md). All strings are owned by the struct. */
typedef struct giza_task {
    int                format_version;
    char              *id;
    char              *title;
    giza_task_state_t  state;
    char              *project_id;
    giza_priority_t    priority;
    char              *scheduled;     /* YYYY-MM-DD or NULL */
    char              *due;           /* YYYY-MM-DD or NULL */
    char              *wait_until;    /* YYYY-MM-DD or NULL */
    char              *waiting_on;
    giza_str_list_t    blocked_by;
    giza_str_list_t    tags;
    char              *resume_note;
    char              *assignee;      /* reserved for PH04 */
    char              *milestone_id;  /* owning milestone ID, or NULL */
    giza_repeat_t      repeat;        /* recurrence rule; NONE = one-off */
    char              *repeat_anchor; /* cadence origin YYYY-MM-DD or NULL */
    char              *repeat_of;     /* source task ID for a successor */
    giza_visibility_t  visibility;    /* reserved for PH04; default private */
    bool               billable;      /* reserved for PH04; default false */
    char              *created_at;
    char              *updated_at;
    char              *completed_at;
    giza_kv_list_t     unknown_fields;
    char              *body;          /* freeform Markdown body */
    size_t             body_len;

    /* Storage metadata (not serialized). */
    char              *file_path;
    uint64_t           disk_hash;
    time_t             mtime;
    bool               dirty;
    bool               conflicted;
    bool               read_only;     /* true if format_version > supported */
    bool               archived;      /* loaded from archive/<YYYY>/ */
} giza_task_t;

/* GizaMilestone (0.3.0; arch/data-model.md). All strings owned. */
typedef struct giza_milestone {
    int                     format_version;
    char                   *id;
    char                   *project_id;
    char                   *name;
    char                   *baseline_date;  /* YYYY-MM-DD or NULL */
    char                   *target_date;    /* YYYY-MM-DD or NULL */
    char                   *condition;
    giza_milestone_status_t status;
    giza_visibility_t       visibility;
    giza_kv_list_t          unknown_fields;
    char                   *notes;
    size_t                  notes_len;

    /* Storage metadata (not serialized). */
    char                   *file_path;
    uint64_t                disk_hash;
    time_t                  mtime;
    bool                    dirty;
    bool                    conflicted;
    bool                    read_only;    /* true if format_version > supported */
} giza_milestone_t;

/* GizaTimeEntry (0.3.1; arch/data-model.md "Time entries"). All
 * strings are owned by the struct. `end` is NULL while running. */

typedef struct giza_time_entry {
    char *id;
    char *task_id;     /* optional */
    char *project_id;  /* optional */
    char *start;       /* UTC timestamp */
    char *end;         /* UTC timestamp, or NULL while running */
    bool  billable;
    int   revision;    /* starts at 1; bumped on correction */
    char *exported_at; /* optional export receipt timestamp */
    char *note;
} giza_time_entry_t;

/* One monthly ledger file (time/<YYYY-MM>.tsv) known to the workspace,
 * with its on-disk hash for conflict detection. Months are registered
 * on load and whenever an entry is added or moved into them. */
typedef struct giza_time_month {
    char    *month;      /* YYYY-MM */
    uint64_t disk_hash;  /* 0 when the file does not exist yet */
    bool     dirty;
} giza_time_month_t;

/* GizaWorkspace (arch/data-model.md). */
typedef struct giza_workspace {
    char              *root_path;
    int                format_version;
    int                default_wip_limit;
    int                stale_days;
    giza_kv_list_t     config_unknown_fields;
    uint64_t           config_disk_hash;
    time_t             config_mtime;
    bool               config_dirty;
    bool               config_conflicted;
    bool               config_read_only;

    giza_project_t    *projects;
    size_t             projects_len;
    size_t             projects_cap;

    giza_task_t       *tasks;
    size_t             tasks_len;
    size_t             tasks_cap;

    giza_milestone_t  *milestones;
    size_t             milestones_len;
    size_t             milestones_cap;

    giza_time_entry_t *time_entries;
    size_t             time_entries_len;
    size_t             time_entries_cap;

    giza_time_month_t *time_months;
    size_t             time_months_len;
    size_t             time_months_cap;

    bool               dirty;
    size_t             conflicts;
    giza_str_list_t    stray_tmps;
    giza_str_list_t    warnings;
} giza_workspace_t;

/* Lifecycle. */
void giza_project_init(giza_project_t *proj);
void giza_project_free(giza_project_t *proj);

void giza_task_init(giza_task_t *task);
void giza_task_free(giza_task_t *task);

void giza_milestone_init(giza_milestone_t *ms);
void giza_milestone_free(giza_milestone_t *ms);
void giza_time_entry_init(giza_time_entry_t *te);
void giza_time_entry_free(giza_time_entry_t *te);

/* Copy the YYYY-MM ledger month of a UTC timestamp into buf (8 bytes).
 * Returns false when ts is not a valid timestamp. */
bool giza_time_month_of(const char *ts, char buf[8]);
/* True when month is a valid YYYY-MM ledger name. */
bool giza_valid_time_month(const char *month);

void giza_workspace_init(giza_workspace_t *ws);
void giza_workspace_free(giza_workspace_t *ws);

/* Heap string replacement helper: frees *dst and replaces with a copy of
 * src (or NULL when src == NULL). Leaves *dst unchanged on GIZA_ERR_NOMEM. */
giza_err_t giza_set_str(char **dst, const char *src);
giza_err_t giza_set_str_len(char **dst, size_t *dst_len,
                            const char *src, size_t len);

/* Validation helpers. */
bool giza_valid_key(const char *s, size_t len);
bool giza_valid_slug(const char *s);
bool giza_valid_id(const char *s);
bool giza_valid_date(const char *s);
bool giza_valid_timestamp(const char *s);

/* Current UTC timestamp formatted as YYYY-MM-DDTHH:MM:SSZ (buf >= 21). */
giza_err_t giza_now_utc(char buf[21]);

/* Workspace queries and mutations (borrowed pointers expire on array growth
 * or giza_workspace_free). */
giza_project_t *giza_workspace_find_project(giza_workspace_t *ws,
                                            const char *id);
const giza_project_t *giza_workspace_find_project_const(
    const giza_workspace_t *ws, const char *id);
giza_project_t *giza_workspace_find_project_by_slug(giza_workspace_t *ws,
                                                    const char *slug);

giza_task_t *giza_workspace_find_task(giza_workspace_t *ws, const char *id);
const giza_task_t *giza_workspace_find_task_const(const giza_workspace_t *ws,
                                                  const char *id);

giza_milestone_t *giza_workspace_find_milestone(giza_workspace_t *ws,
                                                const char *id);
const giza_milestone_t *giza_workspace_find_milestone_const(
    const giza_workspace_t *ws, const char *id);

/* Append a project, task, or milestone to the workspace, transferring
 * ownership on success (zeroing the caller's struct). Rejects duplicate
 * IDs or slugs with GIZA_ERR_DUPLICATE and leaves the caller's struct
 * intact on error. */
giza_err_t giza_workspace_add_project(giza_workspace_t *ws,
                                      giza_project_t *proj,
                                      giza_project_t **out);
giza_err_t giza_workspace_add_task(giza_workspace_t *ws,
                                   giza_task_t *task,
                                   giza_task_t **out);
giza_err_t giza_workspace_add_milestone(giza_workspace_t *ws,
                                        giza_milestone_t *ms,
                                        giza_milestone_t **out);

/* Time-entry lookup and registration (0.3.1). Borrowed pointers expire
 * on array growth or giza_workspace_free. */
giza_time_entry_t *giza_workspace_find_time_entry(giza_workspace_t *ws,
                                                  const char *id);
const giza_time_entry_t *giza_workspace_find_time_entry_const(
    const giza_workspace_t *ws, const char *id);

/* Append a time entry, transferring ownership on success (zeroing the
 * caller's struct) and marking its start month dirty. Rejects duplicate
 * IDs with GIZA_ERR_DUPLICATE. */
giza_err_t giza_workspace_add_time_entry(giza_workspace_t *ws,
                                         giza_time_entry_t *te,
                                         giza_time_entry_t **out);

/* Register a ledger month if new (disk_hash 0) and mark it dirty, so
 * the next save rewrites time/<month>.tsv. */
giza_err_t giza_workspace_time_touch_month(giza_workspace_t *ws,
                                           const char *month);

/* Transition a task's state. Sets completed_at to now_utc when moving to
 * done or cancelled (and clears completed_at when reopening). Updates
 * updated_at to now_utc and marks the task dirty. */
giza_err_t giza_task_set_state(giza_task_t *task, giza_task_state_t state,
                               const char *now_utc);

/* Dependency cycle checking.
 *
 * giza_workspace_would_cycle returns true if adding blocker_id to
 * task_id->blocked_by would create a cycle (including task_id == blocker_id).
 * giza_task_add_blocked_by rejects cycles with GIZA_ERR_CYCLE and skips
 * duplicates cleanly (returning GIZA_OK).
 * giza_workspace_detect_cycles checks all existing tasks for any cycle (e.g.
 * from external hand-edits); returns true if a cycle exists and optionally
 * writes one offending task ID pointer (borrowed from ws) to *out_task_id. */
bool giza_workspace_would_cycle(const giza_workspace_t *ws,
                                const char *task_id,
                                const char *blocker_id);
giza_err_t giza_task_add_blocked_by(const giza_workspace_t *ws,
                                    giza_task_t *task,
                                    const char *blocker_id);
bool giza_workspace_detect_cycles(const giza_workspace_t *ws,
                                  const char **out_task_id);

#ifdef __cplusplus
}
#endif

#endif /* GIZA_MODEL_H */
