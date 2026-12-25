#include "grem.h"
#include "cmdtree.h"
#include "fat32.h"
#include "gui.h"
#include "procsys.h"
#include "string.h"

#define PROMPT_TEXT "$BIBOO > "

typedef struct GremDir {
    struct GremDir* parent;
    FAT_DirList* list;
    uint32 cluster;
    uint32 index;
    char path[256];
} GremDir;

typedef struct GremJob {
    GremDir* dir;
    char* src;
    uint32* prefix;
    uint8* buffer;
    uint32 src_len;
    BOOL cc;
    uint32 matched;
    uint32 cluster_size;
    uint32 cluster;
    uint32 remaining;
    uint32 matches;
    uint32 nmsp_gen;
    uint32 data_gen;
    char path[256];
} GremJob;

void grem_cancel(Process* p) {
    GremJob* job = p->grem_job;
    if (!job) return;
    while (job->dir) {
        GremDir* dir = job->dir;
        job->dir = dir->parent;
        if (dir->list) {
            kfree(dir->list->entries);
            kfree(dir->list);
        }
        kfree(dir);
    }
    if (job->buffer) kfree(job->buffer);
    if (job->prefix) kfree(job->prefix);
    if (job->src) kfree(job->src);
    kfree(job);
    p->grem_job = NULL;
}

static void grem_finish(Process* p, const char* message) {
    GremJob* job = p->grem_job;
    if (message) pbsh_buf_print(p->buf, &p->curr_buf_len, message);
    else if (!job->matches) pbsh_buf_print(p->buf, &p->curr_buf_len, "uhhh nvm i dont remember\n");
    grem_cancel(p);
    trim_pbsh_buf(p->buf, &p->curr_buf_len);
    pbsh_buf_print(p->buf, &p->curr_buf_len, PROMPT_TEXT);
    p->is_scrolled = FALSE;
    is_dirty(TRUE);
}

BOOL grem_start(Process* p, const char* src, BOOL cc) {
    GremJob* job = malloc(sizeof(GremJob));
    if (!job) return FALSE;
    memset(job, 0, sizeof(*job));
    p->grem_job = job;
    job->cc = cc;
    job->src_len = strlen(src);
    job->cluster_size = fat_get_cluster_size();
    job->src = malloc(job->src_len + 1);
    job->prefix = malloc(job->src_len * sizeof(uint32));
    job->buffer = job->cluster_size ? malloc(job->cluster_size) : NULL;
    job->dir = malloc(sizeof(GremDir));
    
    if (job->dir) memset(job->dir, 0, sizeof(GremDir));
    if (!job->src || !job->prefix || !job->buffer || !job->dir) {
        grem_cancel(p);
        return FALSE;
    }
    strcpy(job->src, src);
    if (!cc) {
        for (uint32 i = 0; i < job->src_len; i++)
            job->src[i] = lower(job->src[i]);
    }
    job->prefix[0] = 0;
    for (uint32 i = 1, n = 0; i < job->src_len; i++) {
        while (n && job->src[i] != job->src[n]) n = job->prefix[n - 1];
        if (job->src[i] == job->src[n]) n++;
        job->prefix[i] = n;
    }
    job->dir->cluster = 2;
    job->nmsp_gen = fat_get_namespace_generation();
    job->data_gen = fat_get_content_generation();
    pbsh_buf_print(p->buf, &p->curr_buf_len, "say do you remember...\n");
    return TRUE;
}

static BOOL grem_skip_file(const char* name) {
    const char* ext = strrchr(name, '.');
    return ext && (!strcasecmp(ext, ".rys") || !strcasecmp(ext, ".bmp") ||
                   !strcasecmp(ext, ".png") || !strcasecmp(ext, ".jpg") ||
                   !strcasecmp(ext, ".jpeg") || !strcasecmp(ext, ".gif") ||
                   !strcasecmp(ext, ".webp") || !strcasecmp(ext, ".tif") ||
                   !strcasecmp(ext, ".tiff") || !strcasecmp(ext, ".ico") ||
                   !strcasecmp(ext, ".tga") || !strcasecmp(ext, ".wah") ||
                   !strcasecmp(ext, ".mp3") || !strcasecmp(ext, ".wav"));
}

static void grem_step(Process* p) {
    GremJob* job = p->grem_job;
    if (job->nmsp_gen != fat_get_namespace_generation() ||
        job->data_gen != fat_get_content_generation()) {
        grem_finish(p, "the fs changed?! stop this!\n");
        return;
    }
    if (job->remaining) {
        uint32 size = job->remaining < job->cluster_size ? job->remaining : job->cluster_size;
        if (fat_read_cluster(job->cluster, job->buffer) != 0) {
            grem_finish(p, "can't read file!\n");
            return;
        }
        for (uint32 i = 0; i < size; i++) {
            char c = (char)job->buffer[i];
            if (!job->cc) c = lower(c);
            while (job->matched && c != job->src[job->matched])
                job->matched = job->prefix[job->matched - 1];
            if (c == job->src[job->matched]) job->matched++;
            if (job->matched == job->src_len) {
                pbsh_buf_print(p->buf, &p->curr_buf_len, job->path);
                pbsh_buf_print(p->buf, &p->curr_buf_len, "\n");
                trim_pbsh_buf(p->buf, &p->curr_buf_len);
                p->is_scrolled = FALSE;
                is_dirty(TRUE);
                job->matches++;
                job->remaining = 0;
                return;
            }
        }
        job->remaining -= size;
        if (job->remaining) {
            job->cluster = fat_get_next_clu(job->cluster);
            if (job->cluster < 2 || job->cluster >= 0x0FFFFFF8)
                grem_finish(p, "incomplete file chain\n");
        }
        return;
    }

    GremDir* dir = job->dir;
    if (!dir) {
        grem_finish(p, NULL);
        return;
    }
    if (!dir->list) {
        dir->list = fat_get_dir_ls(dir->cluster);
        if (!dir->list) grem_finish(p, "grem: directory read failed\n");
        return;
    }
    if (dir->index == dir->list->count) {
        job->dir = dir->parent;
        kfree(dir->list->entries);
        kfree(dir->list);
        kfree(dir);
        return;
    }
    FAT_FileEntry* entry = &dir->list->entries[dir->index++];
    if (!strcmp(entry->name, ".") || !strcmp(entry->name, "..")) return;
    if (!(entry->attributes & 0x10) &&
        (entry->size < job->src_len || grem_skip_file(entry->name))) return;
    if (strlen(dir->path) + 1 + strlen(entry->name) >= (int)sizeof(job->path)) {
        grem_finish(p, "grem: path too long\n");
        return;
    }
    if (dir->path[0]) snprintf(job->path, sizeof(job->path), "%s/%s", dir->path, entry->name);
    else snprintf(job->path, sizeof(job->path), "/%s", entry->name);
    if (entry->attributes & 0x10) {
        GremDir* child = malloc(sizeof(GremDir));
        if (!child) {
            grem_finish(p, "grem: out of memory\n");
            return;
        }
        memset(child, 0, sizeof(*child));
        child->parent = dir;
        child->cluster = entry->cluster;
        strcpy(child->path, job->path);
        job->dir = child;
    } else {
        if (entry->cluster < 2 || entry->cluster >= 0x0FFFFFF8) {
            grem_finish(p, "grem: invalid file cluster\n");
            return;
        }
        job->cluster = entry->cluster;
        job->remaining = entry->size;
        job->matched = 0;
    }
}

BOOL grem_update(void) {
    static int next = 0;
    for (int i = 0; i < MAX_PROCESSES; i++) {
        int index = (next + i) % MAX_PROCESSES;
        Process* p = processes[index];
        if (p && p->grem_job) {
            next = (index + 1) % MAX_PROCESSES;
            grem_step(p);
            return TRUE;
        }
    }
    return FALSE;
}
