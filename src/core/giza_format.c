#include "giza_format.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <tam.h>

static void set_perr(giza_parse_err_t *perr, size_t line, const char *msg) {
    if (perr == NULL) {
        return;
    }
    perr->line = line;
    snprintf(perr->message, sizeof perr->message, "%s", msg ? msg : "parse error");
}

static bool has_nul_byte(const char *text, size_t len) {
    return len > 0 && memchr(text, '\0', len) != NULL;
}

static bool parse_nonneg_int(tam_sv_t sv, int *out) {
    long val = 0;
    size_t i;

    if (sv.len == 0) {
        return false;
    }
    for (i = 0; i < sv.len; i++) {
        char c = sv.ptr[i];

        if (c < '0' || c > '9') {
            return false;
        }
        if (val > (INT_MAX - (c - '0')) / 10) {
            return false;
        }
        val = val * 10 + (c - '0');
    }
    *out = (int)val;
    return true;
}

static bool parse_bool_sv(tam_sv_t sv, bool *out) {
    if (tam_sv_eq_cstr(sv, "true")) {
        *out = true;
        return true;
    }
    if (tam_sv_eq_cstr(sv, "false")) {
        *out = false;
        return true;
    }
    return false;
}

static tam_sv_t ltrim_hws(tam_sv_t sv) {
    while (sv.len > 0 && (sv.ptr[0] == ' ' || sv.ptr[0] == '\t')) {
        sv.ptr++;
        sv.len--;
    }
    return sv;
}

static giza_err_t parse_csv_list(tam_sv_t sv, giza_str_list_t *list,
                                 bool validate_ids) {
    tam_sv_t rest = sv;

    while (rest.len > 0) {
        tam_sv_t item;
        tam_sv_t next;
        bool has_more = tam_sv_split_byte(rest, ',', &item, &next);

        item = tam_sv_trim(item);
        if (item.len > 0) {
            if (validate_ids) {
                char *tmp = malloc(item.len + 1);
                bool ok;

                if (tmp == NULL) {
                    return GIZA_ERR_NOMEM;
                }
                memcpy(tmp, item.ptr, item.len);
                tmp[item.len] = '\0';
                ok = giza_valid_id(tmp);
                free(tmp);
                if (!ok) {
                    return GIZA_ERR_PARSE;
                }
            }
            if (giza_str_list_push(list, item.ptr, item.len) != GIZA_OK) {
                return GIZA_ERR_NOMEM;
            }
        }
        if (!has_more) {
            break;
        }
        rest = next;
    }
    return GIZA_OK;
}

static giza_err_t sv_to_cstr(tam_sv_t sv, char **out) {
    return giza_set_str_len(out, NULL, sv.ptr, sv.len);
}

/* Split a header line into key and value (whitespace after ':' stripped).
 * Returns false if the line is malformed. */
static bool split_kv_line(tam_sv_t line, tam_sv_t *out_key, tam_sv_t *out_val) {
    tam_sv_t k;
    tam_sv_t v;

    if (!tam_sv_split_byte(line, ':', &k, &v)) {
        return false;
    }
    if (!giza_valid_key(k.ptr, k.len)) {
        return false;
    }
    *out_key = k;
    *out_val = ltrim_hws(v);
    return true;
}

/* Convert a tam_str_t into a plain malloc() buffer the caller can free(). */
static giza_err_t finish_tam_str(tam_str_t s, char **out, size_t *out_len) {
    size_t len;
    char *buf;

    if (s == NULL) {
        return GIZA_ERR_NOMEM;
    }
    len = tam_str_len(s);
    buf = malloc(len + 1);
    if (buf == NULL) {
        tam_str_free(s);
        return GIZA_ERR_NOMEM;
    }
    if (len > 0) {
        memcpy(buf, s, len);
    }
    buf[len] = '\0';
    tam_str_free(s);
    *out = buf;
    if (out_len != NULL) {
        *out_len = len;
    }
    return GIZA_OK;
}

static tam_str_t append_kv(tam_str_t s, const char *key, const char *val) {
    tam_str_t t;

    if (s == NULL || val == NULL || val[0] == '\0') {
        return s;
    }
    t = tam_str_cat_printf(s, "%s: %s\n", key, val);
    if (t == NULL) {
        tam_str_free(s);
        return NULL;
    }
    return t;
}

static tam_str_t append_kv_int(tam_str_t s, const char *key, int val) {
    tam_str_t t;

    if (s == NULL) {
        return NULL;
    }
    t = tam_str_cat_printf(s, "%s: %d\n", key, val);
    if (t == NULL) {
        tam_str_free(s);
        return NULL;
    }
    return t;
}

static tam_str_t append_str_list(tam_str_t s, const char *key,
                                 const giza_str_list_t *list) {
    size_t i;
    tam_str_t t;

    if (s == NULL || list == NULL || list->len == 0) {
        return s;
    }
    t = tam_str_cat_printf(s, "%s: ", key);
    if (t == NULL) {
        tam_str_free(s);
        return NULL;
    }
    s = t;
    for (i = 0; i < list->len; i++) {
        if (i > 0) {
            t = tam_str_cat(s, ", ");
            if (t == NULL) {
                tam_str_free(s);
                return NULL;
            }
            s = t;
        }
        t = tam_str_cat(s, list->items[i]);
        if (t == NULL) {
            tam_str_free(s);
            return NULL;
        }
        s = t;
    }
    t = tam_str_cat(s, "\n");
    if (t == NULL) {
        tam_str_free(s);
        return NULL;
    }
    return t;
}

static tam_str_t append_unknown_fields(tam_str_t s, const giza_kv_list_t *list) {
    size_t i;
    tam_str_t t;

    if (s == NULL || list == NULL) {
        return s;
    }
    for (i = 0; i < list->len; i++) {
        t = tam_str_cat_printf(s, "%s: %s\n",
                               list->items[i].key, list->items[i].value);
        if (t == NULL) {
            tam_str_free(s);
            return NULL;
        }
        s = t;
    }
    return s;
}

static tam_str_t append_body(tam_str_t s, const char *body, size_t body_len) {
    tam_str_t t;

    if (s == NULL) {
        return NULL;
    }
    t = tam_str_cat(s, "---\n");
    if (t == NULL) {
        tam_str_free(s);
        return NULL;
    }
    s = t;
    if (body != NULL && body_len > 0) {
        t = tam_str_cat_len(s, body, body_len);
        if (t == NULL) {
            tam_str_free(s);
            return NULL;
        }
        s = t;
        if (body[body_len - 1] != '\n') {
            t = tam_str_cat(s, "\n");
            if (t == NULL) {
                tam_str_free(s);
                return NULL;
            }
            s = t;
        }
    }
    return s;
}

giza_err_t giza_parse_config(const char *text, size_t len,
                             giza_workspace_t *ws,
                             giza_parse_err_t *perr) {
    tam_sv_t rest;
    tam_sv_t line;
    size_t lineno = 0;

    if (ws == NULL || (text == NULL && len > 0)) {
        set_perr(perr, 0, "invalid argument");
        return GIZA_ERR_INVALID;
    }
    if (has_nul_byte(text, len)) {
        set_perr(perr, 0, "embedded NUL byte in config");
        return GIZA_ERR_PARSE;
    }

    rest = tam_sv_from_parts(text, len);
    while (tam_sv_next_line(&rest, &line)) {
        tam_sv_t trimmed = tam_sv_trim(line);
        tam_sv_t k;
        tam_sv_t v;

        lineno++;
        if (trimmed.len == 0 || trimmed.ptr[0] == '#') {
            continue;
        }
        if (!split_kv_line(line, &k, &v)) {
            set_perr(perr, lineno, "malformed key: value line in giza.conf");
            return GIZA_ERR_PARSE;
        }
        if (tam_sv_eq_cstr(k, "format")) {
            int fmt = 0;

            if (!parse_nonneg_int(tam_sv_trim(v), &fmt) || fmt < 1) {
                set_perr(perr, lineno, "invalid format version");
                return GIZA_ERR_PARSE;
            }
            ws->format_version = fmt;
            if (fmt > GIZA_FORMAT_VERSION) {
                ws->config_read_only = true;
            }
        } else if (tam_sv_eq_cstr(k, "default_wip_limit")) {
            int lim = 0;

            if (!parse_nonneg_int(tam_sv_trim(v), &lim)) {
                set_perr(perr, lineno, "invalid default_wip_limit");
                return GIZA_ERR_PARSE;
            }
            ws->default_wip_limit = lim;
        } else if (tam_sv_eq_cstr(k, "stale_days")) {
            int days = 0;

            if (!parse_nonneg_int(tam_sv_trim(v), &days)) {
                set_perr(perr, lineno, "invalid stale_days");
                return GIZA_ERR_PARSE;
            }
            ws->stale_days = days;
        } else {
            giza_err_t err = giza_kv_list_push(&ws->config_unknown_fields,
                                               k.ptr, k.len, v.ptr, v.len);
            if (err != GIZA_OK) {
                set_perr(perr, lineno, "out of memory");
                return err;
            }
        }
    }
    return GIZA_OK;
}

giza_err_t giza_format_config(const giza_workspace_t *ws,
                              char **out, size_t *out_len) {
    tam_str_t s;

    if (ws == NULL || out == NULL) {
        return GIZA_ERR_INVALID;
    }
    if (ws->config_read_only || ws->format_version > GIZA_FORMAT_VERSION) {
        return GIZA_ERR_UNSUPPORTED_FORMAT;
    }
    s = tam_str_new("");
    if (s == NULL) {
        return GIZA_ERR_NOMEM;
    }
    s = append_kv_int(s, "format",
                      ws->format_version > 0 ? ws->format_version : GIZA_FORMAT_VERSION);
    s = append_kv_int(s, "default_wip_limit", ws->default_wip_limit);
    s = append_kv_int(s, "stale_days", ws->stale_days);
    s = append_unknown_fields(s, &ws->config_unknown_fields);
    return finish_tam_str(s, out, out_len);
}

giza_err_t giza_parse_project(const char *text, size_t len,
                              giza_project_t *proj,
                              giza_parse_err_t *perr) {
    tam_sv_t rest;
    tam_sv_t line;
    size_t lineno = 0;
    giza_err_t err = GIZA_OK;

    if (proj == NULL || (text == NULL && len > 0)) {
        set_perr(perr, 0, "invalid argument");
        return GIZA_ERR_INVALID;
    }
    if (has_nul_byte(text, len)) {
        set_perr(perr, 0, "embedded NUL byte in project file");
        return GIZA_ERR_PARSE;
    }

    rest = tam_sv_from_parts(text, len);
    while (tam_sv_next_line(&rest, &line)) {
        tam_sv_t trimmed = tam_sv_trim(line);
        tam_sv_t k;
        tam_sv_t v;

        lineno++;
        if (tam_sv_eq_cstr(line, "---")) {
            err = giza_set_str_len(&proj->notes, &proj->notes_len,
                                   rest.ptr, rest.len);
            if (err != GIZA_OK) {
                set_perr(perr, lineno, "out of memory");
                goto fail;
            }
            break;
        }
        if (trimmed.len == 0 || trimmed.ptr[0] == '#') {
            continue;
        }
        if (!split_kv_line(line, &k, &v)) {
            set_perr(perr, lineno, "malformed key: value line in project");
            err = GIZA_ERR_PARSE;
            goto fail;
        }
        if (tam_sv_eq_cstr(k, "format")) {
            int fmt = 0;

            if (!parse_nonneg_int(tam_sv_trim(v), &fmt) || fmt < 1) {
                set_perr(perr, lineno, "invalid format version");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
            proj->format_version = fmt;
            if (fmt > GIZA_FORMAT_VERSION) {
                proj->read_only = true;
            }
        } else if (tam_sv_eq_cstr(k, "id")) {
            err = sv_to_cstr(tam_sv_trim(v), &proj->id);
            if (err != GIZA_OK) {
                goto fail;
            }
            if (!giza_valid_id(proj->id)) {
                set_perr(perr, lineno, "invalid project id");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "slug")) {
            err = sv_to_cstr(tam_sv_trim(v), &proj->slug);
            if (err != GIZA_OK) {
                goto fail;
            }
            if (!giza_valid_slug(proj->slug)) {
                set_perr(perr, lineno, "invalid project slug");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "name")) {
            err = sv_to_cstr(v, &proj->name);
            if (err != GIZA_OK) {
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "status")) {
            char *tmp = NULL;
            bool ok;

            err = sv_to_cstr(tam_sv_trim(v), &tmp);
            if (err != GIZA_OK) {
                goto fail;
            }
            ok = giza_project_status_from_str(tmp, &proj->status);
            free(tmp);
            if (!ok) {
                set_perr(perr, lineno, "invalid project status");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "client")) {
            err = sv_to_cstr(v, &proj->client);
            if (err != GIZA_OK) {
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "wip_limit")) {
            int lim = 0;

            if (!parse_nonneg_int(tam_sv_trim(v), &lim)) {
                set_perr(perr, lineno, "invalid wip_limit");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
            proj->wip_limit = lim;
        } else if (tam_sv_eq_cstr(k, "created_at")) {
            err = sv_to_cstr(tam_sv_trim(v), &proj->created_at);
            if (err != GIZA_OK) {
                goto fail;
            }
            if (!giza_valid_timestamp(proj->created_at)) {
                set_perr(perr, lineno, "invalid created_at timestamp");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "updated_at")) {
            err = sv_to_cstr(tam_sv_trim(v), &proj->updated_at);
            if (err != GIZA_OK) {
                goto fail;
            }
            if (!giza_valid_timestamp(proj->updated_at)) {
                set_perr(perr, lineno, "invalid updated_at timestamp");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
        } else {
            err = giza_kv_list_push(&proj->unknown_fields,
                                    k.ptr, k.len, v.ptr, v.len);
            if (err != GIZA_OK) {
                set_perr(perr, lineno, "out of memory");
                goto fail;
            }
        }
    }

    if (proj->id == NULL || proj->slug == NULL ||
        proj->name == NULL || proj->name[0] == '\0') {
        set_perr(perr, 0, "project missing required id, slug, or name");
        err = GIZA_ERR_PARSE;
        goto fail;
    }
    if (proj->created_at == NULL || proj->updated_at == NULL) {
        set_perr(perr, 0, "project missing required created_at or updated_at");
        err = GIZA_ERR_PARSE;
        goto fail;
    }
    return GIZA_OK;

fail:
    giza_project_free(proj);
    giza_project_init(proj);
    return err;
}

giza_err_t giza_format_project(const giza_project_t *proj,
                               char **out, size_t *out_len) {
    tam_str_t s;

    if (proj == NULL || out == NULL) {
        return GIZA_ERR_INVALID;
    }
    if (proj->read_only || proj->format_version > GIZA_FORMAT_VERSION) {
        return GIZA_ERR_UNSUPPORTED_FORMAT;
    }
    if (proj->id == NULL || proj->slug == NULL || proj->name == NULL) {
        return GIZA_ERR_INVALID;
    }

    s = tam_str_new("");
    if (s == NULL) {
        return GIZA_ERR_NOMEM;
    }
    s = append_kv_int(s, "format",
                      proj->format_version > 0 ? proj->format_version : GIZA_FORMAT_VERSION);
    s = append_kv(s, "id", proj->id);
    s = append_kv(s, "slug", proj->slug);
    s = append_kv(s, "name", proj->name);
    s = append_kv(s, "status", giza_project_status_to_str(proj->status));
    s = append_kv(s, "client", proj->client);
    if (proj->wip_limit >= 0) {
        s = append_kv_int(s, "wip_limit", proj->wip_limit);
    }
    s = append_kv(s, "created_at", proj->created_at);
    s = append_kv(s, "updated_at", proj->updated_at);
    s = append_unknown_fields(s, &proj->unknown_fields);
    s = append_body(s, proj->notes, proj->notes_len);
    return finish_tam_str(s, out, out_len);
}

giza_err_t giza_parse_task(const char *text, size_t len,
                           giza_task_t *task,
                           giza_parse_err_t *perr) {
    tam_sv_t rest;
    tam_sv_t line;
    size_t lineno = 0;
    giza_err_t err = GIZA_OK;

    if (task == NULL || (text == NULL && len > 0)) {
        set_perr(perr, 0, "invalid argument");
        return GIZA_ERR_INVALID;
    }
    if (has_nul_byte(text, len)) {
        set_perr(perr, 0, "embedded NUL byte in task file");
        return GIZA_ERR_PARSE;
    }

    rest = tam_sv_from_parts(text, len);
    while (tam_sv_next_line(&rest, &line)) {
        tam_sv_t trimmed = tam_sv_trim(line);
        tam_sv_t k;
        tam_sv_t v;

        lineno++;
        if (tam_sv_eq_cstr(line, "---")) {
            err = giza_set_str_len(&task->body, &task->body_len,
                                   rest.ptr, rest.len);
            if (err != GIZA_OK) {
                set_perr(perr, lineno, "out of memory");
                goto fail;
            }
            break;
        }
        if (trimmed.len == 0 || trimmed.ptr[0] == '#') {
            continue;
        }
        if (!split_kv_line(line, &k, &v)) {
            set_perr(perr, lineno, "malformed key: value line in task");
            err = GIZA_ERR_PARSE;
            goto fail;
        }
        if (tam_sv_eq_cstr(k, "format")) {
            int fmt = 0;

            if (!parse_nonneg_int(tam_sv_trim(v), &fmt) || fmt < 1) {
                set_perr(perr, lineno, "invalid format version");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
            task->format_version = fmt;
            if (fmt > GIZA_FORMAT_VERSION) {
                task->read_only = true;
            }
        } else if (tam_sv_eq_cstr(k, "id")) {
            err = sv_to_cstr(tam_sv_trim(v), &task->id);
            if (err != GIZA_OK) {
                goto fail;
            }
            if (!giza_valid_id(task->id)) {
                set_perr(perr, lineno, "invalid task id");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "title")) {
            err = sv_to_cstr(v, &task->title);
            if (err != GIZA_OK) {
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "state")) {
            char *tmp = NULL;
            bool ok;

            err = sv_to_cstr(tam_sv_trim(v), &tmp);
            if (err != GIZA_OK) {
                goto fail;
            }
            ok = giza_task_state_from_str(tmp, &task->state);
            free(tmp);
            if (!ok) {
                set_perr(perr, lineno, "invalid task state");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "project") || tam_sv_eq_cstr(k, "project_id")) {
            tam_sv_t tv = tam_sv_trim(v);

            if (tv.len > 0) {
                err = sv_to_cstr(tv, &task->project_id);
                if (err != GIZA_OK) {
                    goto fail;
                }
                if (!giza_valid_id(task->project_id)) {
                    set_perr(perr, lineno, "invalid project id");
                    err = GIZA_ERR_PARSE;
                    goto fail;
                }
            }
        } else if (tam_sv_eq_cstr(k, "priority")) {
            char *tmp = NULL;
            bool ok;

            err = sv_to_cstr(tam_sv_trim(v), &tmp);
            if (err != GIZA_OK) {
                goto fail;
            }
            ok = giza_priority_from_str(tmp, &task->priority);
            free(tmp);
            if (!ok) {
                set_perr(perr, lineno, "invalid priority");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "scheduled")) {
            tam_sv_t tv = tam_sv_trim(v);

            if (tv.len > 0) {
                err = sv_to_cstr(tv, &task->scheduled);
                if (err != GIZA_OK) {
                    goto fail;
                }
                if (!giza_valid_date(task->scheduled)) {
                    set_perr(perr, lineno, "invalid scheduled date");
                    err = GIZA_ERR_PARSE;
                    goto fail;
                }
            }
        } else if (tam_sv_eq_cstr(k, "due")) {
            tam_sv_t tv = tam_sv_trim(v);

            if (tv.len > 0) {
                err = sv_to_cstr(tv, &task->due);
                if (err != GIZA_OK) {
                    goto fail;
                }
                if (!giza_valid_date(task->due)) {
                    set_perr(perr, lineno, "invalid due date");
                    err = GIZA_ERR_PARSE;
                    goto fail;
                }
            }
        } else if (tam_sv_eq_cstr(k, "wait_until")) {
            tam_sv_t tv = tam_sv_trim(v);

            if (tv.len > 0) {
                err = sv_to_cstr(tv, &task->wait_until);
                if (err != GIZA_OK) {
                    goto fail;
                }
                if (!giza_valid_date(task->wait_until)) {
                    set_perr(perr, lineno, "invalid wait_until date");
                    err = GIZA_ERR_PARSE;
                    goto fail;
                }
            }
        } else if (tam_sv_eq_cstr(k, "waiting_on")) {
            err = sv_to_cstr(v, &task->waiting_on);
            if (err != GIZA_OK) {
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "blocked_by")) {
            err = parse_csv_list(v, &task->blocked_by, true);
            if (err != GIZA_OK) {
                set_perr(perr, lineno, "invalid blocked_by list");
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "tags")) {
            err = parse_csv_list(v, &task->tags, false);
            if (err != GIZA_OK) {
                set_perr(perr, lineno, "out of memory");
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "resume_note")) {
            err = sv_to_cstr(v, &task->resume_note);
            if (err != GIZA_OK) {
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "assignee")) {
            err = sv_to_cstr(v, &task->assignee);
            if (err != GIZA_OK) {
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "milestone") || tam_sv_eq_cstr(k, "milestone_id")) {
            tam_sv_t tv = tam_sv_trim(v);

            if (tv.len > 0) {
                err = sv_to_cstr(tv, &task->milestone_id);
                if (err != GIZA_OK) {
                    goto fail;
                }
                if (!giza_valid_id(task->milestone_id)) {
                    set_perr(perr, lineno, "invalid milestone id");
                    err = GIZA_ERR_PARSE;
                    goto fail;
                }
            }
        } else if (tam_sv_eq_cstr(k, "repeat")) {
            char *tmp = NULL;

            err = sv_to_cstr(tam_sv_trim(v), &tmp);
            if (err != GIZA_OK) {
                goto fail;
            }
            if (!giza_repeat_from_str(tmp, &task->repeat)) {
                free(tmp);
                set_perr(perr, lineno, "invalid repeat rule");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
            free(tmp);
        } else if (tam_sv_eq_cstr(k, "repeat_anchor")) {
            tam_sv_t tv = tam_sv_trim(v);

            if (tv.len > 0) {
                err = sv_to_cstr(tv, &task->repeat_anchor);
                if (err != GIZA_OK) {
                    goto fail;
                }
                if (!giza_valid_date(task->repeat_anchor)) {
                    set_perr(perr, lineno, "invalid repeat_anchor date");
                    err = GIZA_ERR_PARSE;
                    goto fail;
                }
            }
        } else if (tam_sv_eq_cstr(k, "repeat_of")) {
            tam_sv_t tv = tam_sv_trim(v);

            if (tv.len > 0) {
                err = sv_to_cstr(tv, &task->repeat_of);
                if (err != GIZA_OK) {
                    goto fail;
                }
                if (!giza_valid_id(task->repeat_of)) {
                    set_perr(perr, lineno, "invalid repeat_of id");
                    err = GIZA_ERR_PARSE;
                    goto fail;
                }
            }
        } else if (tam_sv_eq_cstr(k, "visibility")) {
            char *tmp = NULL;
            bool ok;

            err = sv_to_cstr(tam_sv_trim(v), &tmp);
            if (err != GIZA_OK) {
                goto fail;
            }
            ok = giza_visibility_from_str(tmp, &task->visibility);
            free(tmp);
            if (!ok) {
                set_perr(perr, lineno, "invalid visibility");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "billable")) {
            if (!parse_bool_sv(tam_sv_trim(v), &task->billable)) {
                set_perr(perr, lineno, "invalid billable boolean");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "created_at")) {
            err = sv_to_cstr(tam_sv_trim(v), &task->created_at);
            if (err != GIZA_OK) {
                goto fail;
            }
            if (!giza_valid_timestamp(task->created_at)) {
                set_perr(perr, lineno, "invalid created_at timestamp");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "updated_at")) {
            err = sv_to_cstr(tam_sv_trim(v), &task->updated_at);
            if (err != GIZA_OK) {
                goto fail;
            }
            if (!giza_valid_timestamp(task->updated_at)) {
                set_perr(perr, lineno, "invalid updated_at timestamp");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "completed_at")) {
            tam_sv_t tv = tam_sv_trim(v);

            if (tv.len > 0) {
                err = sv_to_cstr(tv, &task->completed_at);
                if (err != GIZA_OK) {
                    goto fail;
                }
                if (!giza_valid_timestamp(task->completed_at)) {
                    set_perr(perr, lineno, "invalid completed_at timestamp");
                    err = GIZA_ERR_PARSE;
                    goto fail;
                }
            }
        } else {
            err = giza_kv_list_push(&task->unknown_fields,
                                    k.ptr, k.len, v.ptr, v.len);
            if (err != GIZA_OK) {
                set_perr(perr, lineno, "out of memory");
                goto fail;
            }
        }
    }

    if (task->id == NULL || task->title == NULL || task->title[0] == '\0') {
        set_perr(perr, 0, "task missing required id or title");
        err = GIZA_ERR_PARSE;
        goto fail;
    }
    if (task->created_at == NULL || task->updated_at == NULL) {
        set_perr(perr, 0, "task missing required created_at or updated_at");
        err = GIZA_ERR_PARSE;
        goto fail;
    }
    return GIZA_OK;

fail:
    giza_task_free(task);
    giza_task_init(task);
    return err;
}

giza_err_t giza_format_task(const giza_task_t *task,
                            char **out, size_t *out_len) {
    tam_str_t s;

    if (task == NULL || out == NULL) {
        return GIZA_ERR_INVALID;
    }
    if (task->read_only || task->format_version > GIZA_FORMAT_VERSION) {
        return GIZA_ERR_UNSUPPORTED_FORMAT;
    }
    if (task->id == NULL || task->title == NULL) {
        return GIZA_ERR_INVALID;
    }

    s = tam_str_new("");
    if (s == NULL) {
        return GIZA_ERR_NOMEM;
    }
    s = append_kv_int(s, "format",
                      task->format_version > 0 ? task->format_version : GIZA_FORMAT_VERSION);
    s = append_kv(s, "id", task->id);
    s = append_kv(s, "title", task->title);
    s = append_kv(s, "state", giza_task_state_to_str(task->state));
    s = append_kv(s, "project", task->project_id);
    if (task->priority != GIZA_PRIORITY_NONE) {
        s = append_kv(s, "priority", giza_priority_to_str(task->priority));
    }
    s = append_kv(s, "scheduled", task->scheduled);
    s = append_kv(s, "due", task->due);
    s = append_kv(s, "wait_until", task->wait_until);
    s = append_kv(s, "waiting_on", task->waiting_on);
    s = append_str_list(s, "blocked_by", &task->blocked_by);
    s = append_str_list(s, "tags", &task->tags);
    s = append_kv(s, "resume_note", task->resume_note);
    s = append_kv(s, "assignee", task->assignee);
    s = append_kv(s, "milestone", task->milestone_id);
    if (task->repeat.mode != GIZA_REPEAT_NONE) {
        char rule[32];

        if (giza_repeat_to_str(&task->repeat, rule, sizeof rule) >= 0) {
            s = append_kv(s, "repeat", rule);
        }
        s = append_kv(s, "repeat_anchor", task->repeat_anchor);
    }
    s = append_kv(s, "repeat_of", task->repeat_of);
    if (task->visibility != GIZA_VISIBILITY_PRIVATE) {
        s = append_kv(s, "visibility", giza_visibility_to_str(task->visibility));
    }
    if (task->billable) {
        s = append_kv(s, "billable", "true");
    }
    s = append_kv(s, "created_at", task->created_at);
    s = append_kv(s, "updated_at", task->updated_at);
    s = append_kv(s, "completed_at", task->completed_at);
    s = append_unknown_fields(s, &task->unknown_fields);
    s = append_body(s, task->body, task->body_len);
    return finish_tam_str(s, out, out_len);
}

giza_err_t giza_parse_milestone(const char *text, size_t len,
                                giza_milestone_t *ms,
                                giza_parse_err_t *perr) {
    tam_sv_t rest;
    tam_sv_t line;
    size_t lineno = 0;
    giza_err_t err = GIZA_OK;

    if (ms == NULL || (text == NULL && len > 0)) {
        set_perr(perr, 0, "invalid argument");
        return GIZA_ERR_INVALID;
    }
    if (has_nul_byte(text, len)) {
        set_perr(perr, 0, "embedded NUL byte in milestone file");
        return GIZA_ERR_PARSE;
    }

    rest = tam_sv_from_parts(text, len);
    while (tam_sv_next_line(&rest, &line)) {
        tam_sv_t trimmed = tam_sv_trim(line);
        tam_sv_t k;
        tam_sv_t v;

        lineno++;
        if (tam_sv_eq_cstr(line, "---")) {
            err = giza_set_str_len(&ms->notes, &ms->notes_len,
                                   rest.ptr, rest.len);
            if (err != GIZA_OK) {
                set_perr(perr, lineno, "out of memory");
                goto fail;
            }
            break;
        }
        if (trimmed.len == 0 || trimmed.ptr[0] == '#') {
            continue;
        }
        if (!split_kv_line(line, &k, &v)) {
            set_perr(perr, lineno, "malformed key: value line in milestone");
            err = GIZA_ERR_PARSE;
            goto fail;
        }
        if (tam_sv_eq_cstr(k, "format")) {
            int fmt = 0;

            if (!parse_nonneg_int(tam_sv_trim(v), &fmt) || fmt < 1) {
                set_perr(perr, lineno, "invalid format version");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
            ms->format_version = fmt;
            if (fmt > GIZA_FORMAT_VERSION) {
                ms->read_only = true;
            }
        } else if (tam_sv_eq_cstr(k, "id")) {
            err = sv_to_cstr(tam_sv_trim(v), &ms->id);
            if (err != GIZA_OK) {
                goto fail;
            }
            if (!giza_valid_id(ms->id)) {
                set_perr(perr, lineno, "invalid milestone id");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "project") ||
                   tam_sv_eq_cstr(k, "project_id")) {
            tam_sv_t tv = tam_sv_trim(v);

            if (tv.len > 0) {
                err = sv_to_cstr(tv, &ms->project_id);
                if (err != GIZA_OK) {
                    goto fail;
                }
                if (!giza_valid_id(ms->project_id)) {
                    set_perr(perr, lineno, "invalid project id");
                    err = GIZA_ERR_PARSE;
                    goto fail;
                }
            }
        } else if (tam_sv_eq_cstr(k, "name")) {
            err = sv_to_cstr(v, &ms->name);
            if (err != GIZA_OK) {
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "baseline_date")) {
            tam_sv_t tv = tam_sv_trim(v);

            if (tv.len > 0) {
                err = sv_to_cstr(tv, &ms->baseline_date);
                if (err != GIZA_OK) {
                    goto fail;
                }
                if (!giza_valid_date(ms->baseline_date)) {
                    set_perr(perr, lineno, "invalid baseline_date");
                    err = GIZA_ERR_PARSE;
                    goto fail;
                }
            }
        } else if (tam_sv_eq_cstr(k, "target_date")) {
            tam_sv_t tv = tam_sv_trim(v);

            if (tv.len > 0) {
                err = sv_to_cstr(tv, &ms->target_date);
                if (err != GIZA_OK) {
                    goto fail;
                }
                if (!giza_valid_date(ms->target_date)) {
                    set_perr(perr, lineno, "invalid target_date");
                    err = GIZA_ERR_PARSE;
                    goto fail;
                }
            }
        } else if (tam_sv_eq_cstr(k, "condition")) {
            err = sv_to_cstr(v, &ms->condition);
            if (err != GIZA_OK) {
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "status")) {
            char *tmp = NULL;
            bool ok;

            err = sv_to_cstr(tam_sv_trim(v), &tmp);
            if (err != GIZA_OK) {
                goto fail;
            }
            ok = giza_milestone_status_from_str(tmp, &ms->status);
            free(tmp);
            if (!ok) {
                set_perr(perr, lineno, "invalid milestone status");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
        } else if (tam_sv_eq_cstr(k, "visibility")) {
            char *tmp = NULL;
            bool ok;

            err = sv_to_cstr(tam_sv_trim(v), &tmp);
            if (err != GIZA_OK) {
                goto fail;
            }
            ok = giza_visibility_from_str(tmp, &ms->visibility);
            free(tmp);
            if (!ok) {
                set_perr(perr, lineno, "invalid visibility");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
        } else {
            err = giza_kv_list_push(&ms->unknown_fields,
                                    k.ptr, k.len, v.ptr, v.len);
            if (err != GIZA_OK) {
                set_perr(perr, lineno, "out of memory");
                goto fail;
            }
        }
    }

    if (ms->id == NULL || ms->name == NULL || ms->name[0] == '\0') {
        set_perr(perr, 0, "milestone missing required id or name");
        err = GIZA_ERR_PARSE;
        goto fail;
    }
    return GIZA_OK;

fail:
    giza_milestone_free(ms);
    giza_milestone_init(ms);
    return err;
}

giza_err_t giza_format_milestone(const giza_milestone_t *ms,
                                 char **out, size_t *out_len) {
    tam_str_t s;

    if (ms == NULL || out == NULL) {
        return GIZA_ERR_INVALID;
    }
    if (ms->read_only || ms->format_version > GIZA_FORMAT_VERSION) {
        return GIZA_ERR_UNSUPPORTED_FORMAT;
    }
    if (ms->id == NULL || ms->name == NULL) {
        return GIZA_ERR_INVALID;
    }

    s = tam_str_new("");
    if (s == NULL) {
        return GIZA_ERR_NOMEM;
    }
    s = append_kv_int(s, "format",
                      ms->format_version > 0 ? ms->format_version : GIZA_FORMAT_VERSION);
    s = append_kv(s, "id", ms->id);
    s = append_kv(s, "project", ms->project_id);
    s = append_kv(s, "name", ms->name);
    s = append_kv(s, "baseline_date", ms->baseline_date);
    s = append_kv(s, "target_date", ms->target_date);
    s = append_kv(s, "condition", ms->condition);
    s = append_kv(s, "status", giza_milestone_status_to_str(ms->status));
    if (ms->visibility != GIZA_VISIBILITY_PRIVATE) {
        s = append_kv(s, "visibility", giza_visibility_to_str(ms->visibility));
    }
    s = append_unknown_fields(s, &ms->unknown_fields);
    s = append_body(s, ms->notes, ms->notes_len);
    return finish_tam_str(s, out, out_len);
}

/* --------------------------- time ledger --------------------------- */

#define GIZA_TIME_LEDGER_HEADER \
    "id\ttask_id\tproject_id\tstart\tend\tbillable\trevision\texported_at\tnote"

void giza_time_entries_free(giza_time_entry_t *entries, size_t len) {
    size_t i;

    if (entries == NULL) {
        return;
    }
    for (i = 0; i < len; i++) {
        giza_time_entry_free(&entries[i]);
    }
    free(entries);
}

/* Unescape a note field (\t, \n, \\) into a heap string. */
static giza_err_t unescape_note(tam_sv_t sv, char **out) {
    char *buf = malloc(sv.len + 1);
    size_t i;
    size_t pos = 0;

    if (buf == NULL) {
        return GIZA_ERR_NOMEM;
    }
    for (i = 0; i < sv.len; i++) {
        char c = sv.ptr[i];

        if (c != '\\') {
            buf[pos++] = c;
            continue;
        }
        if (i + 1 >= sv.len) {
            free(buf);
            return GIZA_ERR_PARSE;
        }
        i++;
        if (sv.ptr[i] == 't') {
            buf[pos++] = '\t';
        } else if (sv.ptr[i] == 'n') {
            buf[pos++] = '\n';
        } else if (sv.ptr[i] == '\\') {
            buf[pos++] = '\\';
        } else {
            free(buf);
            return GIZA_ERR_PARSE;
        }
    }
    buf[pos] = '\0';
    *out = buf;
    return GIZA_OK;
}

static giza_err_t set_field(char **dst, tam_sv_t sv) {
    if (sv.len == 0) {
        free(*dst);
        *dst = NULL;
        return GIZA_OK;
    }
    return sv_to_cstr(sv, dst);
}

giza_err_t giza_parse_time_ledger(const char *text, size_t len,
                                  giza_time_entry_t **out_entries,
                                  size_t *out_len,
                                  giza_parse_err_t *perr) {
    giza_time_entry_t *entries = NULL;
    size_t entries_len = 0;
    size_t entries_cap = 0;
    tam_sv_t rest;
    tam_sv_t line;
    size_t lineno = 0;
    bool header_seen = false;
    giza_err_t err;

    if (out_entries == NULL || out_len == NULL ||
        (text == NULL && len > 0)) {
        set_perr(perr, 0, "invalid argument");
        return GIZA_ERR_INVALID;
    }
    *out_entries = NULL;
    *out_len = 0;
    if (has_nul_byte(text, len)) {
        set_perr(perr, 0, "embedded NUL byte in time ledger");
        return GIZA_ERR_PARSE;
    }

    rest = tam_sv_from_parts(text, len);
    while (tam_sv_next_line(&rest, &line)) {
        tam_sv_t fields[9];
        size_t nfields = 0;
        tam_sv_t f;
        tam_sv_t nxt;
        bool more = true;
        giza_time_entry_t te;
        int revision = 0;

        lineno++;
        if (!header_seen) {
            if (line.len == 0) {
                continue;
            }
            if (!tam_sv_eq_cstr(line, GIZA_TIME_LEDGER_HEADER)) {
                set_perr(perr, lineno, "invalid time ledger header");
                err = GIZA_ERR_PARSE;
                goto fail;
            }
            header_seen = true;
            continue;
        }
        if (line.len == 0) {
            continue;
        }
        {
            tam_sv_t cur = line;

            while (more) {
                more = tam_sv_split_byte(cur, '\t', &f, &nxt);
                if (nfields < 9) {
                    fields[nfields] = f;
                }
                nfields++;
                cur = nxt;
            }
        }
        if (nfields != 9) {
            set_perr(perr, lineno, "time entry needs exactly 9 fields");
            err = GIZA_ERR_PARSE;
            goto fail;
        }

        giza_time_entry_init(&te);
        err = set_field(&te.id, fields[0]);
        if (err == GIZA_OK) err = set_field(&te.task_id, fields[1]);
        if (err == GIZA_OK) err = set_field(&te.project_id, fields[2]);
        if (err == GIZA_OK) err = set_field(&te.start, fields[3]);
        if (err == GIZA_OK) err = set_field(&te.end, fields[4]);
        if (err == GIZA_OK) err = set_field(&te.exported_at, fields[7]);
        if (err == GIZA_OK) err = unescape_note(fields[8], &te.note);
        if (err != GIZA_OK) {
            giza_time_entry_free(&te);
            set_perr(perr, lineno,
                     err == GIZA_ERR_PARSE ? "invalid note escape"
                                           : "out of memory");
            goto fail;
        }
        if (!parse_bool_sv(fields[5], &te.billable) ||
            !parse_nonneg_int(fields[6], &revision) || revision < 1 ||
            !giza_valid_id(te.id) ||
            (te.task_id != NULL && !giza_valid_id(te.task_id)) ||
            (te.project_id != NULL && !giza_valid_id(te.project_id)) ||
            !giza_valid_timestamp(te.start) ||
            (te.end != NULL &&
             (!giza_valid_timestamp(te.end) ||
              strcmp(te.end, te.start) < 0)) ||
            (te.exported_at != NULL &&
             !giza_valid_timestamp(te.exported_at))) {
            giza_time_entry_free(&te);
            set_perr(perr, lineno, "invalid time entry field");
            err = GIZA_ERR_PARSE;
            goto fail;
        }
        te.revision = revision;

        if (entries_len == entries_cap) {
            size_t new_cap = entries_cap == 0
                                 ? 8
                                 : tam_size_mul(entries_cap, 2);
            giza_time_entry_t *grown;

            if (new_cap == SIZE_MAX) {
                giza_time_entry_free(&te);
                err = GIZA_ERR_NOMEM;
                goto fail;
            }
            grown = tam_reallocarray(entries, new_cap, sizeof *grown);
            if (grown == NULL) {
                giza_time_entry_free(&te);
                err = GIZA_ERR_NOMEM;
                goto fail;
            }
            entries = grown;
            entries_cap = new_cap;
        }
        entries[entries_len++] = te;
    }

    if (!header_seen) {
        set_perr(perr, 0, "missing time ledger header");
        err = GIZA_ERR_PARSE;
        goto fail;
    }
    *out_entries = entries;
    *out_len = entries_len;
    return GIZA_OK;

fail:
    giza_time_entries_free(entries, entries_len);
    return err;
}

static tam_str_t append_escaped_note(tam_str_t s, const char *note) {
    tam_str_t t;
    const char *p;

    if (s == NULL) {
        return NULL;
    }
    if (note == NULL) {
        return s;
    }
    for (p = note; *p != '\0'; p++) {
        if (*p == '\t') {
            t = tam_str_cat(s, "\\t");
        } else if (*p == '\n') {
            t = tam_str_cat(s, "\\n");
        } else if (*p == '\\') {
            t = tam_str_cat(s, "\\\\");
        } else {
            t = tam_str_cat_printf(s, "%c", *p);
        }
        if (t == NULL) {
            tam_str_free(s);
            return NULL;
        }
        s = t;
    }
    return s;
}

giza_err_t giza_format_time_ledger(const giza_time_entry_t *entries,
                                   size_t len, char **out,
                                   size_t *out_len) {
    tam_str_t s;
    size_t i;

    if (out == NULL || (entries == NULL && len > 0)) {
        return GIZA_ERR_INVALID;
    }
    s = tam_str_new(GIZA_TIME_LEDGER_HEADER "\n");
    if (s == NULL) {
        return GIZA_ERR_NOMEM;
    }
    for (i = 0; i < len; i++) {
        const giza_time_entry_t *te = &entries[i];
        tam_str_t t;

        if (te->id == NULL || te->start == NULL) {
            tam_str_free(s);
            return GIZA_ERR_INVALID;
        }
        t = tam_str_cat_printf(
            s, "%s\t%s\t%s\t%s\t%s\t%s\t%d\t%s\t", te->id,
            te->task_id != NULL ? te->task_id : "",
            te->project_id != NULL ? te->project_id : "", te->start,
            te->end != NULL ? te->end : "",
            te->billable ? "true" : "false", te->revision,
            te->exported_at != NULL ? te->exported_at : "");
        if (t == NULL) {
            tam_str_free(s);
            return GIZA_ERR_NOMEM;
        }
        s = append_escaped_note(t, te->note);
        if (s == NULL) {
            return GIZA_ERR_NOMEM;
        }
        t = tam_str_cat(s, "\n");
        if (t == NULL) {
            tam_str_free(s);
            return GIZA_ERR_NOMEM;
        }
        s = t;
    }
    return finish_tam_str(s, out, out_len);
}
