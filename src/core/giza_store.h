#ifndef GIZA_STORE_H
#define GIZA_STORE_H

/* Plain-text workspace storage, atomic saves, stray temp-file detection,
 * and external-edit conflict detection (arch/file-format.md). */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "giza_format.h"
#include "giza_model.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Deterministic 64-bit content hash (first 64 bits of SHA-256). */
uint64_t giza_hash64(const void *data, size_t len);

/* Create a new workspace directory at root_path (projects/, tasks/,
 * milestones/, and giza.conf written atomically) and initialize *ws. */
giza_err_t giza_workspace_create(const char *root_path, giza_workspace_t *ws);

/* Load an existing workspace from root_path into *ws (which is initialized
 * by this call; caller frees with giza_workspace_free).
 *
 * Scans root_path, projects/, tasks/, milestones/, and archive/<YYYY>/
 * in sorted order.
 * Stray *.tmp.* files are recorded in ws->stray_tmps and never applied or
 * deleted. Higher format_version files are loaded read_only with a warning. */
giza_err_t giza_workspace_load(const char *root_path, giza_workspace_t *ws,
                               giza_parse_err_t *perr);

/* Save giza.conf, a project, or a task atomically.
 *
 * When force is false, re-reads any existing target file on disk and compares
 * its 64-bit hash against disk_hash. If the file changed externally (or was
 * deleted externally), refuses to overwrite, marks the record conflicted, and
 * returns GIZA_ERR_CONFLICT.
 *
 * Returns GIZA_ERR_UNSUPPORTED_FORMAT if the record is read_only (format > 1). */
giza_err_t giza_save_config(giza_workspace_t *ws, bool force);
giza_err_t giza_save_project(giza_workspace_t *ws, giza_project_t *proj,
                             bool force);
giza_err_t giza_save_task(giza_workspace_t *ws, giza_task_t *task, bool force);
giza_err_t giza_save_milestone(giza_workspace_t *ws, giza_milestone_t *ms,
                               bool force);

/* Save one monthly time ledger (time/<month>.tsv) from the entries whose
 * start falls in month, atomically and with the usual conflict check
 * against the hash recorded at load. giza_save_time_entries saves every
 * dirty month. Older builds ignore the time/ directory entirely. */
giza_err_t giza_save_time_month(giza_workspace_t *ws, const char *month,
                                bool force);
giza_err_t giza_save_time_entries(giza_workspace_t *ws);

/* Save giza.conf (if dirty) and every dirty project, task, and milestone
 * in ws without forcing over conflicts. Returns GIZA_OK if all succeeded,
 * or the first error encountered. */
giza_err_t giza_workspace_save(giza_workspace_t *ws);

/* Reload a task from its on-disk file, discarding unsaved local edits and
 * clearing any conflict flag. */
giza_err_t giza_task_reload(giza_workspace_t *ws, giza_task_t *task,
                            giza_parse_err_t *perr);

/* Save a conflicted task's local edits to a sidecar file in tasks/
 * (<id>.conflict-<unique>.md) without touching the on-disk original.
 * On success, stores the allocated sidecar path in *out_path if non-NULL
 * (caller frees). */
giza_err_t giza_task_save_conflict_copy(const giza_workspace_t *ws,
                                        const giza_task_t *task,
                                        char **out_path);

#ifdef __cplusplus
}
#endif

#endif /* GIZA_STORE_H */
