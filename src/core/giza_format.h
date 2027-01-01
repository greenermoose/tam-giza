#ifndef GIZA_FORMAT_H
#define GIZA_FORMAT_H

/* Plain-text parser and canonical writer for tam-giza (arch/file-format.md).
 *
 * Parses and formats giza.conf, projects/<slug>.md, and tasks/<id>.md.
 * Unknown header fields are preserved verbatim in original order, and
 * Markdown body text is preserved byte-for-byte. */

#include <stddef.h>

#include "giza_model.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct giza_parse_err {
    size_t line;          /* 1-based line number, or 0 for whole-file error */
    char   message[128];  /* human-readable diagnostic */
} giza_parse_err_t;

/* Parse giza.conf text into an initialized workspace's config fields.
 * On error, returns a negative giza_err_t and fills *perr if non-NULL. */
giza_err_t giza_parse_config(const char *text, size_t len,
                             giza_workspace_t *ws,
                             giza_parse_err_t *perr);

/* Format giza.conf canonically. On success, writes a heap-allocated buffer
 * (caller frees with free()) to *out and its byte length to *out_len.
 * Returns GIZA_ERR_UNSUPPORTED_FORMAT if ws->config_read_only is true. */
giza_err_t giza_format_config(const giza_workspace_t *ws,
                              char **out, size_t *out_len);

/* Parse a project record file into an initialized giza_project_t.
 * On error, frees any partial allocations in *proj and fills *perr. */
giza_err_t giza_parse_project(const char *text, size_t len,
                              giza_project_t *proj,
                              giza_parse_err_t *perr);

/* Format a project record canonically. Caller frees *out with free().
 * Returns GIZA_ERR_UNSUPPORTED_FORMAT if proj->read_only is true. */
giza_err_t giza_format_project(const giza_project_t *proj,
                               char **out, size_t *out_len);

/* Parse a task record file into an initialized giza_task_t.
 * On error, frees any partial allocations in *task and fills *perr. */
giza_err_t giza_parse_task(const char *text, size_t len,
                           giza_task_t *task,
                           giza_parse_err_t *perr);

/* Format a task record canonically. Caller frees *out with free().
 * Returns GIZA_ERR_UNSUPPORTED_FORMAT if task->read_only is true. */
giza_err_t giza_format_task(const giza_task_t *task,
                            char **out, size_t *out_len);

/* Parse a milestone record file into an initialized giza_milestone_t.
 * On error, frees any partial allocations in *ms and fills *perr. */
giza_err_t giza_parse_milestone(const char *text, size_t len,
                                giza_milestone_t *ms,
                                giza_parse_err_t *perr);

/* Format a milestone record canonically. Caller frees *out with free().
 * Returns GIZA_ERR_UNSUPPORTED_FORMAT if ms->read_only is true. */
giza_err_t giza_format_milestone(const giza_milestone_t *ms,
                                 char **out, size_t *out_len);

/* Parse one monthly time ledger (time/<YYYY-MM>.tsv; arch/file-format.md).
 * On success *out_entries is a heap array of *out_len initialized entries
 * (caller frees with giza_time_entries_free). On error *out_entries is
 * NULL and any partial entries are freed. */
giza_err_t giza_parse_time_ledger(const char *text, size_t len,
                                  giza_time_entry_t **out_entries,
                                  size_t *out_len,
                                  giza_parse_err_t *perr);

/* Format entries as a canonical ledger file (fixed header row plus one
 * line per entry, in the order given). Caller frees *out with free(). */
giza_err_t giza_format_time_ledger(const giza_time_entry_t *entries,
                                   size_t len, char **out, size_t *out_len);

void giza_time_entries_free(giza_time_entry_t *entries, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* GIZA_FORMAT_H */
