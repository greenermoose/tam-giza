#include "giza_store.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <tam.h>

#define GIZA_MAX_RECORD_BYTES (4u * 1024u * 1024u)

uint64_t giza_hash64(const void *data, size_t len) {
    tam_sha256_t ctx;
    uint8_t digest[TAM_SHA256_LEN];
    uint64_t h = 0;
    size_t i;

    tam_sha256_init(&ctx);
    if (len > 0 && data != NULL) {
        tam_sha256_update(&ctx, data, len);
    }
    tam_sha256_final(&ctx, digest);
    for (i = 0; i < 8; i++) {
        h = (h << 8) | (uint64_t)digest[i];
    }
    return h;
}

static bool is_stray_tmp_name(const char *name) {
    return name != NULL && strstr(name, ".tmp.") != NULL;
}

/* Sidecars written by giza_task_save_conflict_copy are preserved
 * user copies, not records: never load them as tasks (their content
 * carries the original task's ID, which would fail the whole load
 * as a duplicate). */
static bool is_conflict_copy_name(const char *name) {
    return name != NULL && strstr(name, ".conflict-") != NULL;
}

static bool has_md_suffix(const char *name) {
    size_t len;

    if (name == NULL) {
        return false;
    }
    len = strlen(name);
    return len > 3 && strcmp(name + len - 3, ".md") == 0;
}

static int cmp_cstr_ptr(const void *a, const void *b) {
    const char *const *sa = a;
    const char *const *sb = b;

    return strcmp(*sa, *sb);
}

static giza_err_t list_dir_sorted(const char *dir_path, giza_str_list_t *out) {
    DIR *dp;
    struct dirent *de;

    dp = opendir(dir_path);
    if (dp == NULL) {
        if (errno == ENOENT) {
            return GIZA_OK;
        }
        return GIZA_ERR_IO;
    }
    for (;;) {
        errno = 0;
        de = readdir(dp);
        if (de == NULL) {
            if (errno != 0) {
                closedir(dp);
                return GIZA_ERR_IO;
            }
            break;
        }
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) {
            continue;
        }
        if (giza_str_list_push(out, de->d_name, strlen(de->d_name)) != GIZA_OK) {
            closedir(dp);
            return GIZA_ERR_NOMEM;
        }
    }
    closedir(dp);
    if (out->len > 1) {
        qsort(out->items, out->len, sizeof *out->items, cmp_cstr_ptr);
    }
    return GIZA_OK;
}

static giza_err_t add_warning(giza_workspace_t *ws, const char *msg) {
    if (ws == NULL || msg == NULL) {
        return GIZA_OK;
    }
    return giza_str_list_push(&ws->warnings, msg, strlen(msg));
}

static giza_err_t record_stray(giza_workspace_t *ws, const char *rel_prefix,
                               const char *name) {
    char *rel;
    giza_err_t err;

    if (rel_prefix == NULL || rel_prefix[0] == '\0') {
        return giza_str_list_push(&ws->stray_tmps, name, strlen(name));
    }
    rel = tam_path_join(rel_prefix, name);
    if (rel == NULL) {
        return GIZA_ERR_NOMEM;
    }
    err = giza_str_list_push(&ws->stray_tmps, rel, strlen(rel));
    free(rel);
    return err;
}

static giza_err_t read_file_and_stat(const char *path, char **out_buf,
                                     size_t *out_len, uint64_t *out_hash,
                                     time_t *out_mtime) {
    struct stat st;
    char *buf;
    size_t len = 0;

    if (stat(path, &st) != 0) {
        return (errno == ENOENT) ? GIZA_ERR_NOT_FOUND : GIZA_ERR_IO;
    }
    buf = tam_fs_read(path, GIZA_MAX_RECORD_BYTES, &len);
    if (buf == NULL) {
        return (errno == ENOENT) ? GIZA_ERR_NOT_FOUND : GIZA_ERR_IO;
    }
    *out_buf = buf;
    if (out_len != NULL) {
        *out_len = len;
    }
    if (out_hash != NULL) {
        *out_hash = giza_hash64(buf, len);
    }
    if (out_mtime != NULL) {
        *out_mtime = st.st_mtime;
    }
    return GIZA_OK;
}

static giza_err_t check_disk_conflict(const char *path, uint64_t expected_hash) {
    char *disk_buf = NULL;
    size_t disk_len = 0;
    uint64_t disk_hash = 0;
    giza_err_t err;

    err = read_file_and_stat(path, &disk_buf, &disk_len, &disk_hash, NULL);
    free(disk_buf);
    if (err == GIZA_ERR_NOT_FOUND) {
        /* If we loaded a file from disk (expected_hash != 0) and it vanished,
         * someone deleted or moved it externally. */
        return (expected_hash != 0) ? GIZA_ERR_CONFLICT : GIZA_OK;
    }
    if (err != GIZA_OK) {
        return err;
    }
    if (expected_hash == 0 || disk_hash != expected_hash) {
        return GIZA_ERR_CONFLICT;
    }
    return GIZA_OK;
}

static giza_err_t atomic_write_file(const char *path, const char *buf,
                                    size_t len, uint64_t *out_hash,
                                    time_t *out_mtime) {
    int rc;
    struct stat st;

    if (len > GIZA_MAX_RECORD_BYTES) return GIZA_ERR_INVALID;
    rc = tam_fs_write_atomic(path, buf, len, TAM_FS_KEEP_MODE, 0644);
    if (rc < 0) {
        return GIZA_ERR_IO;
    }
    if (out_hash != NULL) {
        *out_hash = giza_hash64(buf, len);
    }
    if (out_mtime != NULL) {
        if (stat(path, &st) == 0) {
            *out_mtime = st.st_mtime;
        }
    }
    return GIZA_OK;
}

giza_err_t giza_workspace_create(const char *root_path, giza_workspace_t *ws) {
    char *projects_dir = NULL;
    char *tasks_dir = NULL;
    char *milestones_dir = NULL;
    giza_err_t err;

    if (root_path == NULL || root_path[0] == '\0' || ws == NULL) {
        return GIZA_ERR_INVALID;
    }
    giza_workspace_init(ws);
    err = giza_set_str(&ws->root_path, root_path);
    if (err != GIZA_OK) {
        goto fail;
    }
    projects_dir = tam_path_join(root_path, "projects");
    tasks_dir = tam_path_join(root_path, "tasks");
    milestones_dir = tam_path_join(root_path, "milestones");
    if (projects_dir == NULL || tasks_dir == NULL || milestones_dir == NULL) {
        err = GIZA_ERR_NOMEM;
        goto fail;
    }
    if (!tam_fs_mkdir_p(root_path, 0755) ||
        !tam_fs_mkdir_p(projects_dir, 0755) ||
        !tam_fs_mkdir_p(tasks_dir, 0755) ||
        !tam_fs_mkdir_p(milestones_dir, 0755)) {
        err = GIZA_ERR_IO;
        goto fail;
    }
    err = giza_save_config(ws, true);
    if (err != GIZA_OK) {
        goto fail;
    }
    free(projects_dir);
    free(tasks_dir);
    free(milestones_dir);
    return GIZA_OK;

fail:
    free(projects_dir);
    free(tasks_dir);
    free(milestones_dir);
    giza_workspace_free(ws);
    return err;
}

static giza_err_t load_projects_dir(giza_workspace_t *ws,
                                    giza_parse_err_t *perr) {
    char *dir = tam_path_join(ws->root_path, "projects");
    giza_str_list_t names = {0};
    giza_err_t err;
    size_t i;

    if (dir == NULL) {
        return GIZA_ERR_NOMEM;
    }
    err = list_dir_sorted(dir, &names);
    if (err != GIZA_OK) {
        free(dir);
        return err;
    }
    for (i = 0; i < names.len; i++) {
        const char *name = names.items[i];
        char *full;
        char *buf = NULL;
        size_t len = 0;
        uint64_t hash = 0;
        time_t mtime = 0;
        giza_project_t proj;

        if (is_stray_tmp_name(name)) {
            err = record_stray(ws, "projects", name);
            if (err != GIZA_OK) {
                goto out;
            }
            continue;
        }
        if (!has_md_suffix(name)) {
            continue;
        }
        full = tam_path_join(dir, name);
        if (full == NULL) {
            err = GIZA_ERR_NOMEM;
            goto out;
        }
        err = read_file_and_stat(full, &buf, &len, &hash, &mtime);
        if (err != GIZA_OK) {
            free(full);
            goto out;
        }
        giza_project_init(&proj);
        err = giza_parse_project(buf, len, &proj, perr);
        free(buf);
        if (err != GIZA_OK) {
            free(full);
            giza_project_free(&proj);
            goto out;
        }
        proj.file_path = full;
        proj.disk_hash = hash;
        proj.mtime = mtime;
        if (proj.read_only) {
            char warn[256];

            snprintf(warn, sizeof warn,
                     "projects/%s uses newer format %d (read-only; upgrade tam-giza)",
                     name, proj.format_version);
            err = add_warning(ws, warn);
            if (err != GIZA_OK) {
                giza_project_free(&proj);
                goto out;
            }
        }
        err = giza_workspace_add_project(ws, &proj, NULL);
        if (err != GIZA_OK) {
            giza_project_free(&proj);
            goto out;
        }
    }

out:
    giza_str_list_free(&names);
    free(dir);
    return err;
}

static giza_err_t load_milestones_dir(giza_workspace_t *ws,
                                      giza_parse_err_t *perr) {
    char *dir = tam_path_join(ws->root_path, "milestones");
    giza_str_list_t names = {0};
    giza_err_t err;
    size_t i;

    if (dir == NULL) {
        return GIZA_ERR_NOMEM;
    }
    err = list_dir_sorted(dir, &names);
    if (err != GIZA_OK) {
        free(dir);
        return err;
    }
    for (i = 0; i < names.len; i++) {
        const char *name = names.items[i];
        char *full;
        char *buf = NULL;
        size_t len = 0;
        uint64_t hash = 0;
        time_t mtime = 0;
        giza_milestone_t ms;

        if (is_stray_tmp_name(name)) {
            err = record_stray(ws, "milestones", name);
            if (err != GIZA_OK) {
                goto out;
            }
            continue;
        }
        if (!has_md_suffix(name) || is_conflict_copy_name(name)) {
            continue;
        }
        full = tam_path_join(dir, name);
        if (full == NULL) {
            err = GIZA_ERR_NOMEM;
            goto out;
        }
        err = read_file_and_stat(full, &buf, &len, &hash, &mtime);
        if (err != GIZA_OK) {
            free(full);
            goto out;
        }
        giza_milestone_init(&ms);
        err = giza_parse_milestone(buf, len, &ms, perr);
        free(buf);
        if (err != GIZA_OK) {
            free(full);
            giza_milestone_free(&ms);
            goto out;
        }
        ms.file_path = full;
        ms.disk_hash = hash;
        ms.mtime = mtime;
        if (ms.read_only) {
            char warn[256];

            snprintf(warn, sizeof warn,
                     "milestones/%s uses newer format %d (read-only; upgrade tam-giza)",
                     name, ms.format_version);
            err = add_warning(ws, warn);
            if (err != GIZA_OK) {
                giza_milestone_free(&ms);
                goto out;
            }
        }
        err = giza_workspace_add_milestone(ws, &ms, NULL);
        if (err != GIZA_OK) {
            giza_milestone_free(&ms);
            goto out;
        }
    }

out:
    giza_str_list_free(&names);
    free(dir);
    return err;
}

static giza_err_t load_tasks_from_dir(giza_workspace_t *ws,
                                      const char *dir_path,
                                      const char *rel_prefix,
                                      bool archived,
                                      giza_parse_err_t *perr) {
    giza_str_list_t names = {0};
    giza_err_t err;
    size_t i;

    err = list_dir_sorted(dir_path, &names);
    if (err != GIZA_OK) {
        return err;
    }
    for (i = 0; i < names.len; i++) {
        const char *name = names.items[i];
        char *full;
        char *buf = NULL;
        size_t len = 0;
        uint64_t hash = 0;
        time_t mtime = 0;
        giza_task_t task;

        if (is_stray_tmp_name(name)) {
            err = record_stray(ws, rel_prefix, name);
            if (err != GIZA_OK) {
                goto out;
            }
            continue;
        }
        if (!has_md_suffix(name) || is_conflict_copy_name(name)) {
            continue;
        }
        full = tam_path_join(dir_path, name);
        if (full == NULL) {
            err = GIZA_ERR_NOMEM;
            goto out;
        }
        err = read_file_and_stat(full, &buf, &len, &hash, &mtime);
        if (err != GIZA_OK) {
            free(full);
            goto out;
        }
        giza_task_init(&task);
        err = giza_parse_task(buf, len, &task, perr);
        free(buf);
        if (err != GIZA_OK) {
            free(full);
            giza_task_free(&task);
            goto out;
        }
        task.file_path = full;
        task.disk_hash = hash;
        task.mtime = mtime;
        task.archived = archived;
        if (task.read_only) {
            char warn[256];

            snprintf(warn, sizeof warn,
                     "%s/%s uses newer format %d (read-only; upgrade tam-giza)",
                     rel_prefix, name, task.format_version);
            err = add_warning(ws, warn);
            if (err != GIZA_OK) {
                giza_task_free(&task);
                goto out;
            }
        }
        err = giza_workspace_add_task(ws, &task, NULL);
        if (err != GIZA_OK) {
            giza_task_free(&task);
            goto out;
        }
    }

out:
    giza_str_list_free(&names);
    return err;
}

static giza_time_month_t *time_month_state(giza_workspace_t *ws,
                                           const char *month) {
    size_t i;

    for (i = 0; i < ws->time_months_len; i++) {
        if (strcmp(ws->time_months[i].month, month) == 0) {
            return &ws->time_months[i];
        }
    }
    return NULL;
}

static bool has_tsv_suffix(const char *name) {
    size_t len;

    if (name == NULL) {
        return false;
    }
    len = strlen(name);
    return len > 4 && strcmp(name + len - 4, ".tsv") == 0;
}

static giza_err_t load_time_dir(giza_workspace_t *ws,
                                giza_parse_err_t *perr) {
    char *dir = tam_path_join(ws->root_path, "time");
    giza_str_list_t names = {0};
    giza_err_t err;
    size_t i;

    if (dir == NULL) {
        return GIZA_ERR_NOMEM;
    }
    err = list_dir_sorted(dir, &names);
    if (err != GIZA_OK) {
        free(dir);
        return err;
    }
    for (i = 0; i < names.len; i++) {
        const char *name = names.items[i];
        char *full;
        char *buf = NULL;
        char month[8];
        size_t len = 0;
        uint64_t hash = 0;
        giza_time_entry_t *entries = NULL;
        size_t entries_len = 0;
        size_t j;

        if (is_stray_tmp_name(name)) {
            err = record_stray(ws, "time", name);
            if (err != GIZA_OK) {
                goto out;
            }
            continue;
        }
        if (!has_tsv_suffix(name) || strlen(name) != 11) {
            continue;
        }
        memcpy(month, name, 7);
        month[7] = '\0';
        if (!giza_valid_time_month(month)) {
            continue;
        }
        full = tam_path_join(dir, name);
        if (full == NULL) {
            err = GIZA_ERR_NOMEM;
            goto out;
        }
        err = read_file_and_stat(full, &buf, &len, &hash, NULL);
        free(full);
        if (err != GIZA_OK) {
            goto out;
        }
        err = giza_parse_time_ledger(buf, len, &entries, &entries_len, perr);
        free(buf);
        if (err != GIZA_OK) {
            goto out;
        }
        for (j = 0; j < entries_len; j++) {
            char entry_month[8];

            if (!giza_time_month_of(entries[j].start, entry_month) ||
                strcmp(entry_month, month) != 0) {
                if (perr != NULL) {
                    perr->line = 0;
                    snprintf(perr->message, sizeof perr->message,
                             "time entry in wrong month file %s", name);
                }
                giza_time_entries_free(entries, entries_len);
                err = GIZA_ERR_PARSE;
                goto out;
            }
        }
        err = giza_workspace_time_touch_month(ws, month);
        if (err == GIZA_OK) {
            giza_time_month_t *state = time_month_state(ws, month);

            if (state != NULL) {
                state->disk_hash = hash;
                state->dirty = false;
            }
            for (j = 0; j < entries_len && err == GIZA_OK; j++) {
                err = giza_workspace_add_time_entry(ws, &entries[j], NULL);
                if (err != GIZA_OK) {
                    for (; j < entries_len; j++) {
                        giza_time_entry_free(&entries[j]);
                    }
                }
            }
            /* add_time_entry re-marked the month dirty; loading is clean. */
            state = time_month_state(ws, month);
            if (state != NULL) {
                state->dirty = false;
            }
        }
        free(entries);
        if (err != GIZA_OK) {
            goto out;
        }
    }

out:
    giza_str_list_free(&names);
    free(dir);
    return err;
}

static giza_err_t load_archive_dir(giza_workspace_t *ws,
                                   giza_parse_err_t *perr) {
    char *archive_dir = tam_path_join(ws->root_path, "archive");
    giza_str_list_t years = {0};
    giza_err_t err;
    size_t i;

    if (archive_dir == NULL) {
        return GIZA_ERR_NOMEM;
    }
    err = list_dir_sorted(archive_dir, &years);
    if (err != GIZA_OK) {
        free(archive_dir);
        return err;
    }
    for (i = 0; i < years.len; i++) {
        const char *entry = years.items[i];
        char *sub_dir;
        char *rel;
        struct stat st;

        if (is_stray_tmp_name(entry)) {
            err = record_stray(ws, "archive", entry);
            if (err != GIZA_OK) {
                goto out;
            }
            continue;
        }
        sub_dir = tam_path_join(archive_dir, entry);
        if (sub_dir == NULL) {
            err = GIZA_ERR_NOMEM;
            goto out;
        }
        if (stat(sub_dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
            free(sub_dir);
            continue;
        }
        rel = tam_path_join("archive", entry);
        if (rel == NULL) {
            free(sub_dir);
            err = GIZA_ERR_NOMEM;
            goto out;
        }
        err = load_tasks_from_dir(ws, sub_dir, rel, true, perr);
        free(rel);
        free(sub_dir);
        if (err != GIZA_OK) {
            goto out;
        }
    }

out:
    giza_str_list_free(&years);
    free(archive_dir);
    return err;
}

giza_err_t giza_workspace_load(const char *root_path, giza_workspace_t *ws,
                               giza_parse_err_t *perr) {
    struct stat st;
    giza_str_list_t root_entries = {0};
    char *conf_path = NULL;
    char *tasks_dir = NULL;
    char *conf_buf = NULL;
    size_t conf_len = 0;
    uint64_t conf_hash = 0;
    time_t conf_mtime = 0;
    giza_err_t err;
    size_t i;

    if (root_path == NULL || root_path[0] == '\0' || ws == NULL) {
        return GIZA_ERR_INVALID;
    }
    if (stat(root_path, &st) != 0 || !S_ISDIR(st.st_mode)) {
        return GIZA_ERR_NOT_FOUND;
    }

    giza_workspace_init(ws);
    err = giza_set_str(&ws->root_path, root_path);
    if (err != GIZA_OK) {
        goto fail;
    }

    /* Check root directory for stray temp files. */
    err = list_dir_sorted(root_path, &root_entries);
    if (err != GIZA_OK) {
        goto fail;
    }
    for (i = 0; i < root_entries.len; i++) {
        if (is_stray_tmp_name(root_entries.items[i])) {
            err = record_stray(ws, "", root_entries.items[i]);
            if (err != GIZA_OK) {
                goto fail;
            }
        }
    }
    giza_str_list_free(&root_entries);

    /* Load giza.conf if present. */
    conf_path = tam_path_join(root_path, "giza.conf");
    if (conf_path == NULL) {
        err = GIZA_ERR_NOMEM;
        goto fail;
    }
    err = read_file_and_stat(conf_path, &conf_buf, &conf_len,
                             &conf_hash, &conf_mtime);
    if (err == GIZA_OK) {
        err = giza_parse_config(conf_buf, conf_len, ws, perr);
        free(conf_buf);
        conf_buf = NULL;
        if (err != GIZA_OK) {
            goto fail;
        }
        ws->config_disk_hash = conf_hash;
        ws->config_mtime = conf_mtime;
        if (ws->config_read_only) {
            char warn[256];

            snprintf(warn, sizeof warn,
                     "giza.conf uses newer format %d (read-only; upgrade tam-giza)",
                     ws->format_version);
            err = add_warning(ws, warn);
            if (err != GIZA_OK) {
                goto fail;
            }
        }
    } else if (err != GIZA_ERR_NOT_FOUND) {
        goto fail;
    }
    free(conf_path);
    conf_path = NULL;

    err = load_projects_dir(ws, perr);
    if (err != GIZA_OK) {
        goto fail;
    }

    tasks_dir = tam_path_join(root_path, "tasks");
    if (tasks_dir == NULL) {
        err = GIZA_ERR_NOMEM;
        goto fail;
    }
    err = load_tasks_from_dir(ws, tasks_dir, "tasks", false, perr);
    free(tasks_dir);
    tasks_dir = NULL;
    if (err != GIZA_OK) {
        goto fail;
    }

    err = load_milestones_dir(ws, perr);
    if (err != GIZA_OK) {
        goto fail;
    }

    err = load_time_dir(ws, perr);
    if (err != GIZA_OK) {
        goto fail;
    }

    err = load_archive_dir(ws, perr);
    if (err != GIZA_OK) {
        goto fail;
    }

    return GIZA_OK;

fail:
    giza_str_list_free(&root_entries);
    free(conf_buf);
    free(conf_path);
    free(tasks_dir);
    giza_workspace_free(ws);
    return err;
}

giza_err_t giza_save_config(giza_workspace_t *ws, bool force) {
    char *path = NULL;
    char *buf = NULL;
    size_t len = 0;
    giza_err_t err;

    if (ws == NULL || ws->root_path == NULL) {
        return GIZA_ERR_INVALID;
    }
    if (ws->config_read_only || ws->format_version > GIZA_FORMAT_VERSION) {
        return GIZA_ERR_UNSUPPORTED_FORMAT;
    }
    path = tam_path_join(ws->root_path, "giza.conf");
    if (path == NULL) {
        return GIZA_ERR_NOMEM;
    }
    if (!force) {
        err = check_disk_conflict(path, ws->config_disk_hash);
        if (err == GIZA_ERR_CONFLICT) {
            if (!ws->config_conflicted) {
                ws->config_conflicted = true;
                ws->conflicts++;
            }
            free(path);
            return GIZA_ERR_CONFLICT;
        }
        if (err != GIZA_OK) {
            free(path);
            return err;
        }
    }
    err = giza_format_config(ws, &buf, &len);
    if (err != GIZA_OK) {
        free(path);
        return err;
    }
    err = atomic_write_file(path, buf, len,
                            &ws->config_disk_hash, &ws->config_mtime);
    free(buf);
    free(path);
    if (err != GIZA_OK) {
        return err;
    }
    ws->config_dirty = false;
    if (ws->config_conflicted) {
        ws->config_conflicted = false;
        if (ws->conflicts > 0) {
            ws->conflicts--;
        }
    }
    return GIZA_OK;
}

static char *project_target_path(const giza_workspace_t *ws,
                                 const giza_project_t *proj) {
    char *dir;
    char *name;
    char *full;
    size_t slen;

    if (proj->file_path != NULL) {
        return strdup(proj->file_path);
    }
    dir = tam_path_join(ws->root_path, "projects");
    if (dir == NULL) {
        return NULL;
    }
    slen = strlen(proj->slug);
    name = malloc(slen + 4);
    if (name == NULL) {
        free(dir);
        return NULL;
    }
    memcpy(name, proj->slug, slen);
    memcpy(name + slen, ".md", 4);
    full = tam_path_join(dir, name);
    free(name);
    free(dir);
    return full;
}

giza_err_t giza_save_project(giza_workspace_t *ws, giza_project_t *proj,
                             bool force) {
    char *projects_dir = NULL;
    char *path = NULL;
    char *buf = NULL;
    size_t len = 0;
    giza_err_t err;

    if (ws == NULL || ws->root_path == NULL || proj == NULL ||
        proj->slug == NULL || !giza_valid_slug(proj->slug)) {
        return GIZA_ERR_INVALID;
    }
    if (proj->read_only || proj->format_version > GIZA_FORMAT_VERSION) {
        return GIZA_ERR_UNSUPPORTED_FORMAT;
    }
    projects_dir = tam_path_join(ws->root_path, "projects");
    if (projects_dir == NULL) {
        return GIZA_ERR_NOMEM;
    }
    if (!tam_fs_mkdir_p(projects_dir, 0755)) {
        free(projects_dir);
        return GIZA_ERR_IO;
    }
    free(projects_dir);

    path = project_target_path(ws, proj);
    if (path == NULL) {
        return GIZA_ERR_NOMEM;
    }
    if (!force) {
        err = check_disk_conflict(path, proj->disk_hash);
        if (err == GIZA_ERR_CONFLICT) {
            if (!proj->conflicted) {
                proj->conflicted = true;
                ws->conflicts++;
            }
            free(path);
            return GIZA_ERR_CONFLICT;
        }
        if (err != GIZA_OK) {
            free(path);
            return err;
        }
    }
    err = giza_format_project(proj, &buf, &len);
    if (err != GIZA_OK) {
        free(path);
        return err;
    }
    err = atomic_write_file(path, buf, len, &proj->disk_hash, &proj->mtime);
    free(buf);
    if (err != GIZA_OK) {
        free(path);
        return err;
    }
    if (proj->file_path == NULL) {
        proj->file_path = path;
    } else {
        free(path);
    }
    proj->dirty = false;
    if (proj->conflicted) {
        proj->conflicted = false;
        if (ws->conflicts > 0) {
            ws->conflicts--;
        }
    }
    return GIZA_OK;
}

static char *task_target_path(const giza_workspace_t *ws,
                              const giza_task_t *task) {
    char *dir;
    char *name;
    char *full;
    size_t ilen;

    if (task->file_path != NULL) {
        return strdup(task->file_path);
    }
    dir = tam_path_join(ws->root_path, "tasks");
    if (dir == NULL) {
        return NULL;
    }
    ilen = strlen(task->id);
    name = malloc(ilen + 4);
    if (name == NULL) {
        free(dir);
        return NULL;
    }
    memcpy(name, task->id, ilen);
    memcpy(name + ilen, ".md", 4);
    full = tam_path_join(dir, name);
    free(name);
    free(dir);
    return full;
}

giza_err_t giza_save_task(giza_workspace_t *ws, giza_task_t *task, bool force) {
    char *tasks_dir = NULL;
    char *path = NULL;
    char *buf = NULL;
    size_t len = 0;
    giza_err_t err;

    if (ws == NULL || ws->root_path == NULL || task == NULL ||
        task->id == NULL || !giza_valid_id(task->id)) {
        return GIZA_ERR_INVALID;
    }
    if (task->read_only || task->format_version > GIZA_FORMAT_VERSION) {
        return GIZA_ERR_UNSUPPORTED_FORMAT;
    }
    tasks_dir = tam_path_join(ws->root_path, "tasks");
    if (tasks_dir == NULL) {
        return GIZA_ERR_NOMEM;
    }
    if (!tam_fs_mkdir_p(tasks_dir, 0755)) {
        free(tasks_dir);
        return GIZA_ERR_IO;
    }
    free(tasks_dir);

    path = task_target_path(ws, task);
    if (path == NULL) {
        return GIZA_ERR_NOMEM;
    }
    if (!force) {
        err = check_disk_conflict(path, task->disk_hash);
        if (err == GIZA_ERR_CONFLICT) {
            if (!task->conflicted) {
                task->conflicted = true;
                ws->conflicts++;
            }
            free(path);
            return GIZA_ERR_CONFLICT;
        }
        if (err != GIZA_OK) {
            free(path);
            return err;
        }
    }
    err = giza_format_task(task, &buf, &len);
    if (err != GIZA_OK) {
        free(path);
        return err;
    }
    err = atomic_write_file(path, buf, len, &task->disk_hash, &task->mtime);
    free(buf);
    if (err != GIZA_OK) {
        free(path);
        return err;
    }
    if (task->file_path == NULL) {
        task->file_path = path;
    } else {
        free(path);
    }
    task->dirty = false;
    if (task->conflicted) {
        task->conflicted = false;
        if (ws->conflicts > 0) {
            ws->conflicts--;
        }
    }
    return GIZA_OK;
}

static char *milestone_target_path(const giza_workspace_t *ws,
                                   const giza_milestone_t *ms) {
    char *dir;
    char *name;
    char *full;
    size_t ilen;

    if (ms->file_path != NULL) {
        return strdup(ms->file_path);
    }
    dir = tam_path_join(ws->root_path, "milestones");
    if (dir == NULL) {
        return NULL;
    }
    ilen = strlen(ms->id);
    name = malloc(ilen + 4);
    if (name == NULL) {
        free(dir);
        return NULL;
    }
    memcpy(name, ms->id, ilen);
    memcpy(name + ilen, ".md", 4);
    full = tam_path_join(dir, name);
    free(name);
    free(dir);
    return full;
}

giza_err_t giza_save_milestone(giza_workspace_t *ws, giza_milestone_t *ms,
                               bool force) {
    char *milestones_dir = NULL;
    char *path = NULL;
    char *buf = NULL;
    size_t len = 0;
    giza_err_t err;

    if (ws == NULL || ws->root_path == NULL || ms == NULL ||
        ms->id == NULL || !giza_valid_id(ms->id)) {
        return GIZA_ERR_INVALID;
    }
    if (ms->read_only || ms->format_version > GIZA_FORMAT_VERSION) {
        return GIZA_ERR_UNSUPPORTED_FORMAT;
    }
    milestones_dir = tam_path_join(ws->root_path, "milestones");
    if (milestones_dir == NULL) {
        return GIZA_ERR_NOMEM;
    }
    if (!tam_fs_mkdir_p(milestones_dir, 0755)) {
        free(milestones_dir);
        return GIZA_ERR_IO;
    }
    free(milestones_dir);

    path = milestone_target_path(ws, ms);
    if (path == NULL) {
        return GIZA_ERR_NOMEM;
    }
    if (!force) {
        err = check_disk_conflict(path, ms->disk_hash);
        if (err == GIZA_ERR_CONFLICT) {
            if (!ms->conflicted) {
                ms->conflicted = true;
                ws->conflicts++;
            }
            free(path);
            return GIZA_ERR_CONFLICT;
        }
        if (err != GIZA_OK) {
            free(path);
            return err;
        }
    }
    err = giza_format_milestone(ms, &buf, &len);
    if (err != GIZA_OK) {
        free(path);
        return err;
    }
    err = atomic_write_file(path, buf, len, &ms->disk_hash, &ms->mtime);
    free(buf);
    if (err != GIZA_OK) {
        free(path);
        return err;
    }
    if (ms->file_path == NULL) {
        ms->file_path = path;
    } else {
        free(path);
    }
    ms->dirty = false;
    if (ms->conflicted) {
        ms->conflicted = false;
        if (ws->conflicts > 0) {
            ws->conflicts--;
        }
    }
    return GIZA_OK;
}

static int cmp_time_entry(const void *a, const void *b) {
    const giza_time_entry_t *ea = a;
    const giza_time_entry_t *eb = b;
    int by_start = strcmp(ea->start, eb->start);

    if (by_start != 0) {
        return by_start;
    }
    return strcmp(ea->id, eb->id);
}

giza_err_t giza_save_time_month(giza_workspace_t *ws, const char *month,
                                bool force) {
    char *time_dir = NULL;
    char *fname = NULL;
    char *path = NULL;
    char *buf = NULL;
    size_t len = 0;
    giza_time_entry_t *month_entries = NULL;
    size_t month_len = 0;
    size_t i;
    giza_time_month_t *state;
    giza_err_t err;
    int n;

    if (ws == NULL || ws->root_path == NULL ||
        !giza_valid_time_month(month)) {
        return GIZA_ERR_INVALID;
    }
    state = time_month_state(ws, month);
    if (state == NULL) {
        err = giza_workspace_time_touch_month(ws, month);
        if (err != GIZA_OK) {
            return err;
        }
        state = time_month_state(ws, month);
    }
    if (state == NULL) {
        return GIZA_ERR_INVALID;
    }

    for (i = 0; i < ws->time_entries_len; i++) {
        char entry_month[8];

        if (giza_time_month_of(ws->time_entries[i].start, entry_month) &&
            strcmp(entry_month, month) == 0) {
            month_len++;
        }
    }
    if (month_len > 0) {
        size_t pos = 0;

        month_entries = malloc(month_len * sizeof *month_entries);
        if (month_entries == NULL) {
            return GIZA_ERR_NOMEM;
        }
        for (i = 0; i < ws->time_entries_len; i++) {
            char entry_month[8];

            if (giza_time_month_of(ws->time_entries[i].start, entry_month) &&
                strcmp(entry_month, month) == 0) {
                month_entries[pos++] = ws->time_entries[i];
            }
        }
        if (month_len > 1) {
            qsort(month_entries, month_len, sizeof *month_entries,
                  cmp_time_entry);
        }
    }

    time_dir = tam_path_join(ws->root_path, "time");
    if (time_dir == NULL) {
        free(month_entries);
        return GIZA_ERR_NOMEM;
    }
    if (!tam_fs_mkdir_p(time_dir, 0755)) {
        free(time_dir);
        free(month_entries);
        return GIZA_ERR_IO;
    }
    n = snprintf(NULL, 0, "%s.tsv", month);
    fname = malloc((size_t)n + 1);
    if (fname == NULL) {
        free(time_dir);
        free(month_entries);
        return GIZA_ERR_NOMEM;
    }
    snprintf(fname, (size_t)n + 1, "%s.tsv", month);
    path = tam_path_join(time_dir, fname);
    free(fname);
    free(time_dir);
    if (path == NULL) {
        free(month_entries);
        return GIZA_ERR_NOMEM;
    }

    if (!force) {
        err = check_disk_conflict(path, state->disk_hash);
        if (err != GIZA_OK) {
            free(path);
            free(month_entries);
            return err;
        }
    }
    err = giza_format_time_ledger(month_entries, month_len, &buf, &len);
    free(month_entries);
    if (err != GIZA_OK) {
        free(path);
        return err;
    }
    err = atomic_write_file(path, buf, len, &state->disk_hash, NULL);
    free(buf);
    free(path);
    if (err != GIZA_OK) {
        return err;
    }
    /* The months array may have grown during touch above; state was
     * re-found after that, and nothing grows it during the write. */
    state->dirty = false;
    return GIZA_OK;
}

giza_err_t giza_save_time_entries(giza_workspace_t *ws) {
    giza_err_t first_err = GIZA_OK;
    size_t i;

    if (ws == NULL) {
        return GIZA_ERR_INVALID;
    }
    for (i = 0; i < ws->time_months_len; i++) {
        if (ws->time_months[i].dirty) {
            char month_copy[8];
            giza_err_t err;

            /* Copy: saving touches nothing, but stay safe against a
             * state pointer into the array. */
            memcpy(month_copy, ws->time_months[i].month, 8);
            err = giza_save_time_month(ws, month_copy, false);
            if (err != GIZA_OK && first_err == GIZA_OK) {
                first_err = err;
            }
        }
    }
    return first_err;
}

giza_err_t giza_workspace_save(giza_workspace_t *ws) {
    giza_err_t first_err = GIZA_OK;
    size_t i;

    if (ws == NULL) {
        return GIZA_ERR_INVALID;
    }
    if (ws->config_dirty) {
        giza_err_t err = giza_save_config(ws, false);

        if (err != GIZA_OK && first_err == GIZA_OK) {
            first_err = err;
        }
    }
    for (i = 0; i < ws->projects_len; i++) {
        if (ws->projects[i].dirty || ws->projects[i].disk_hash == 0) {
            giza_err_t err = giza_save_project(ws, &ws->projects[i], false);

            if (err != GIZA_OK && first_err == GIZA_OK) {
                first_err = err;
            }
        }
    }
    for (i = 0; i < ws->tasks_len; i++) {
        if (ws->tasks[i].dirty || ws->tasks[i].disk_hash == 0) {
            giza_err_t err = giza_save_task(ws, &ws->tasks[i], false);

            if (err != GIZA_OK && first_err == GIZA_OK) {
                first_err = err;
            }
        }
    }
    for (i = 0; i < ws->milestones_len; i++) {
        if (ws->milestones[i].dirty || ws->milestones[i].disk_hash == 0) {
            giza_err_t err = giza_save_milestone(ws, &ws->milestones[i], false);

            if (err != GIZA_OK && first_err == GIZA_OK) {
                first_err = err;
            }
        }
    }
    {
        giza_err_t err = giza_save_time_entries(ws);

        if (err != GIZA_OK && first_err == GIZA_OK) {
            first_err = err;
        }
    }
    ws->dirty = (first_err != GIZA_OK);
    return first_err;
}

giza_err_t giza_task_reload(giza_workspace_t *ws, giza_task_t *task,
                            giza_parse_err_t *perr) {
    char *path;
    char *buf = NULL;
    size_t len = 0;
    uint64_t hash = 0;
    time_t mtime = 0;
    giza_task_t fresh;
    bool was_conflicted;
    bool was_archived;
    giza_err_t err;

    if (ws == NULL || task == NULL || task->file_path == NULL) {
        return GIZA_ERR_INVALID;
    }
    path = strdup(task->file_path);
    if (path == NULL) {
        return GIZA_ERR_NOMEM;
    }
    err = read_file_and_stat(path, &buf, &len, &hash, &mtime);
    if (err != GIZA_OK) {
        free(path);
        return err;
    }
    giza_task_init(&fresh);
    err = giza_parse_task(buf, len, &fresh, perr);
    free(buf);
    if (err != GIZA_OK) {
        free(path);
        giza_task_free(&fresh);
        return err;
    }
    was_conflicted = task->conflicted;
    was_archived = task->archived;

    fresh.file_path = path;
    fresh.disk_hash = hash;
    fresh.mtime = mtime;
    fresh.archived = was_archived;

    giza_task_free(task);
    *task = fresh;

    if (was_conflicted && ws->conflicts > 0) {
        ws->conflicts--;
    }
    return GIZA_OK;
}

giza_err_t giza_task_save_conflict_copy(const giza_workspace_t *ws,
                                        const giza_task_t *task,
                                        char **out_path) {
    char *tasks_dir = NULL;
    char *fname = NULL;
    char *full = NULL;
    char *buf = NULL;
    size_t len = 0;
    int n;
    giza_err_t err;

    if (ws == NULL || ws->root_path == NULL || task == NULL || task->id == NULL) {
        return GIZA_ERR_INVALID;
    }
    err = giza_format_task(task, &buf, &len);
    if (err != GIZA_OK) {
        return err;
    }
    tasks_dir = tam_path_join(ws->root_path, "tasks");
    if (tasks_dir == NULL) {
        free(buf);
        return GIZA_ERR_NOMEM;
    }
    if (!tam_fs_mkdir_p(tasks_dir, 0755)) {
        free(tasks_dir);
        free(buf);
        return GIZA_ERR_IO;
    }
    n = snprintf(NULL, 0, "%s.conflict-XXXXXX.md", task->id);
    if (n < 0) {
        free(tasks_dir);
        free(buf);
        return GIZA_ERR_IO;
    }
    fname = malloc((size_t)n + 1);
    if (fname == NULL) {
        free(tasks_dir);
        free(buf);
        return GIZA_ERR_NOMEM;
    }
    snprintf(fname, (size_t)n + 1, "%s.conflict-XXXXXX.md", task->id);
    full = tam_path_join(tasks_dir, fname);
    free(fname);
    free(tasks_dir);
    if (full == NULL) {
        free(buf);
        return GIZA_ERR_NOMEM;
    }
    /* Reserve a distinct path even for repeated conflicts in one session. */
    int fd = mkstemps(full, 3);
    if (fd < 0) {
        err = GIZA_ERR_IO;
    } else {
        err = close(fd) == 0 ? atomic_write_file(full, buf, len, NULL, NULL)
                             : GIZA_ERR_IO;
        if (err != GIZA_OK) unlink(full);
    }
    free(buf);
    if (err != GIZA_OK) {
        free(full);
        return err;
    }
    if (out_path != NULL) {
        *out_path = full;
    } else {
        free(full);
    }
    return GIZA_OK;
}
