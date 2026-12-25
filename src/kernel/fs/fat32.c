#include "fat32.h"
#include "console.h"
#include "ide.h"
#include "string.h"
#include "kheap.h"
#include "serial.h"
#include "utils.h"

#define DRIVE 0
#define FAT_CACHE_SIZE 5
#define OFFSET_ATTRIB 0x0B
#define OFFSET_CLUS_HI 0x14
#define OFFSET_CLUS_LOW 0x1A
#define FLAG_LFN 0x0F

uint32 g_bytes_per_sector;
uint32 g_DataSectionLBA;
uint8 g_FAT_Cache[FAT_CACHE_SIZE * 512];
fat_bpb* g_fat_bpb;
static uint32 g_fat_namespace_gen;
static uint32 g_fat_content_gen;
const char LFN_idxs[] = {1,3,5,7,9,14,16,18,20,22,24,28,30};
uint32 g_last_fat_sector = -1;

uint32 FAT_ClusterToLba(uint32 cluster) {
    return g_DataSectionLBA + (cluster - 2) * g_fat_bpb->sectors_per_cluster;
}

void FAT_readfat(uint32 lba_index) {
    ide_read_sectors(DRIVE, FAT_CACHE_SIZE, g_fat_bpb->reserved_sector_count + lba_index, g_FAT_Cache);
}

fat_bpb* fat_read_bpb() {
    fat_bpb* bpb = kmalloc(sizeof(fat_bpb));
    if (!bpb) return NULL;
    
    uint8* sector_buf = kmalloc(512);
    if (!sector_buf) {
        kfree(bpb);
        return NULL;
    }
    
    // read primary boot sector
    if (ide_read_sectors(DRIVE, 1, 0, sector_buf) != 0) {
        // fallback boot (6)
        if (ide_read_sectors(DRIVE, 1, 6, sector_buf) != 0) {
            kfree(sector_buf);
            kfree(bpb);
            return NULL;
        }
    }
    
    memcpy(bpb, sector_buf, sizeof(fat_bpb));
    kfree(sector_buf);
    return bpb;
}

uint8* load_cluster(int clu) {
    uint8* buf = kmalloc(g_fat_bpb->sectors_per_cluster * g_fat_bpb->bytes_per_sector);
    ide_read_sectors(DRIVE, g_fat_bpb->sectors_per_cluster, FAT_ClusterToLba(clu), buf);
    return buf;
}

void ide_read_cluster_into_buffer(int clu, uint8* buffer) {
    ide_read_sectors(DRIVE, g_fat_bpb->sectors_per_cluster, FAT_ClusterToLba(clu), buffer);
}

uint32 fat_get_entry(uint32 cluster) {
    uint32 fat_index = cluster * 4;
    uint32 fat_index_sector = fat_index / g_bytes_per_sector;
    uint32 fat_ent_offset = fat_index % g_bytes_per_sector;

    if (g_last_fat_sector == (uint32)-1 || fat_index_sector < g_last_fat_sector || fat_index_sector >= g_last_fat_sector + FAT_CACHE_SIZE) {
        FAT_readfat(fat_index_sector);
        g_last_fat_sector = fat_index_sector;
    }

    uint32 cache_sector_offset = fat_index_sector - g_last_fat_sector;
    uint32 cache_offset = (cache_sector_offset * g_bytes_per_sector) + fat_ent_offset;

    return *(uint32*)(g_FAT_Cache + cache_offset);
}

uint32 fat_get_next_clu(uint32 curr_cluster) {
    uint32 next_cluster = fat_get_entry(curr_cluster);
    return (next_cluster >= 0x0FFFFFF8) ? (uint32)-1 : next_cluster;
}

uint32 fat_get_cluster_size(void) {
    if (!g_fat_bpb) return 0;
    return (uint32)g_fat_bpb->sectors_per_cluster * g_fat_bpb->bytes_per_sector;
}

int fat_read_cluster(uint32 cluster, void* buffer) {
    if (!g_fat_bpb || cluster < 2 || cluster >= 0x0FFFFFF8 || !buffer) return -1;
    return ide_read_sectors(DRIVE, g_fat_bpb->sectors_per_cluster,
                            FAT_ClusterToLba(cluster), buffer);
}

static int fat_set_entry(uint32 cluster, uint32 value) {
    uint32 fat_index = cluster * 4;
    uint32 fat_index_sector = fat_index / g_bytes_per_sector;
    uint32 fat_ent_offset = fat_index % g_bytes_per_sector;

    // read sector with FAT entry
    char* sector_buf = kmalloc(g_bytes_per_sector);
    if (!sector_buf) return -1;

    if (ide_read_sectors(DRIVE, 1, g_fat_bpb->reserved_sector_count + fat_index_sector, (uint8*)sector_buf) != 0) {
        kfree(sector_buf);
        return -1;
    }

    *(uint32*)(sector_buf + fat_ent_offset) = value;

    //write back to disk
    int wres = ide_write_sectors(DRIVE, 1, g_fat_bpb->reserved_sector_count + fat_index_sector, (uint8*)sector_buf);

    kfree(sector_buf);

    // invalidate cache
    g_last_fat_sector = (uint32)-1;

    if (wres != 0) {
        kprint("[FAT32] fat_set_entry: write failed for cluster %d (err %d)\n", cluster, wres);
        return -1;
    }
    return 0;
}

static uint32 fat_find_free_cluster() {
    uint32 total_clusters = (g_fat_bpb->total_sectors_32 - g_DataSectionLBA) / g_fat_bpb->sectors_per_cluster;
    for (uint32 i = 2; i < total_clusters; i++) {
        if (fat_get_entry(i) == 0) {
            return i;
        }
    }
    return (uint32)-1;
}

#define MAX_LFN_ORDS 21

static uint8 lfn_chksum(const uint8* sfn) {
    uint8 sum = 0;
    for (int i = 11; i > 0; i--) {
        sum = ((sum & 1) ? 0x80 : 0) + (sum >> 1) + *sfn++;
    }
    return sum;
}

static char fat_upper(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c; }
static char fat_lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }

static BOOL fat_name_eq_ci(const char* a, const char* b) {
    while (*a && *b) {
        if (fat_upper(*a) != fat_upper(*b)) return FALSE;
        a++; b++;
    }
    return *a == *b;
}

typedef struct {
    char name[MAX_FILENAME_LEN + 1];
    uint32 expected;
    uint8 crc;
    BOOL ok;
    int count;
    uint32 clu[MAX_LFN_ORDS];
    uint32 off[MAX_LFN_ORDS];
} fat_lfn_state;

static void fat_lfn_reset(fat_lfn_state* s) {
    memset(s->name, 0, sizeof(s->name));
    s->expected = 0;
    s->crc = 0;
    s->ok = FALSE;
    s->count = 0;
}

static void fat_lfn_feed(fat_lfn_state* s, const uint8* e, uint32 clu, uint32 off) {
    uint8 first = e[0];
    uint32 ord = first & 0x1F;

    if (first & 0x40) { //last slot
        fat_lfn_reset(s);
        s->expected = ord;
        s->crc = e[13];
        s->ok = (ord >= 1 && ord < MAX_LFN_ORDS);
    }

    if (!s->ok || s->expected == 0 || ord != s->expected || e[13] != s->crc) {
        s->ok = FALSE;
        return;
    }

    uint32 base = (ord - 1) * 13;
    for (int i = 0; i < 13; i++) {
        uint16 ch = (uint16)(e[LFN_idxs[i]] | (e[LFN_idxs[i] + 1] << 8));
        if (ch == 0x0000 || ch == 0xFFFF) break; //terminate
        if (base + i < MAX_FILENAME_LEN)
            s->name[base + i] = (ch <= 0xFF) ? (char)ch : '?';
    }

    if (s->count < MAX_LFN_ORDS) {
        s->clu[s->count] = clu;
        s->off[s->count] = off;
        s->count++;
    }
    s->expected--;
}

static BOOL valid_lfn(const fat_lfn_state* s, const uint8* sfn_entry) {
    return s->ok && s->expected == 0 && s->count > 0 && lfn_chksum(sfn_entry) == s->crc;
}

typedef struct {
    uint32 clu;
    uint32 off;
    int lfn_count;
    uint32 lfn_clu[MAX_LFN_ORDS];
    uint32 lfn_off[MAX_LFN_ORDS];
} fat_loc;

static BOOL valid_char(char c) {
    if (c >= 'A' && c <= 'Z') return TRUE;
    if (c >= '0' && c <= '9') return TRUE;
    if (c <= 0x20 || (unsigned char)c >= 0x80) return FALSE;
    return strchr("$%'-_@~`!(){}^#&", c) != NULL;
}

static BOOL good_boy(const char* name, char* out) {
    memset(out, ' ', 11);
    int n = 0, e = 0;
    BOOL in_ext = FALSE;
    for (const char* p = name; *p; p++) {
        char c = fat_upper(*p);
        if (c == '.') {
            if (in_ext || n == 0) return FALSE;
            in_ext = TRUE;
            continue;
        }
        if (!valid_char(c)) return FALSE;
        if (!in_ext) { if (n >= 8) return FALSE; out[n++] = c; }
        else { if (e >= 3) return FALSE; out[8 + e++] = c; }
    }
    if (n == 0) return FALSE;
    if (in_ext && e == 0) return FALSE;
    return TRUE;
}

static int fat_locate(uint32 parent_clu, const char* name, fat_loc* loc, FAT_dirent* out_de) {
    if (!name || !*name) return -1;

    char want_sfn[11];
    BOOL name_is_83 = good_boy(name, want_sfn);

    uint32 cluster_size = g_fat_bpb->sectors_per_cluster * g_fat_bpb->bytes_per_sector;
    fat_lfn_state lfn;
    fat_lfn_reset(&lfn);

    uint32 clu = parent_clu;
    while (clu >= 2 && clu < 0x0FFFFFF8) {
        uint8* buf = load_cluster(clu);
        if (!buf) return -1;

        for (uint32 off = 0; off < cluster_size; off += 32) {
            uint8 first = buf[off];
            uint8 attr = buf[off + OFFSET_ATTRIB];

            if (first == 0x00) { kfree(buf); return -1; } //end dir
            if (first == 0xE5) { fat_lfn_reset(&lfn); continue; } //deleted

            if ((attr & FLAG_LFN) == FLAG_LFN) {
                fat_lfn_feed(&lfn, buf + off, clu, off);
                continue;
            }
            if (attr & 0x08) { fat_lfn_reset(&lfn); continue; } //vol

            BOOL match = FALSE;
            if (valid_lfn(&lfn, buf + off) && fat_name_eq_ci(lfn.name, name))
                match = TRUE;
            else if (name_is_83 && memcmp(buf + off, want_sfn, 11) == 0)
                match = TRUE;

            if (match) {
                if (out_de) memcpy(out_de, buf + off, sizeof(FAT_dirent));
                if (loc) {
                    loc->clu = clu;
                    loc->off = off;
                    loc->lfn_count = 0;
                    if (valid_lfn(&lfn, buf + off)) {
                        loc->lfn_count = lfn.count;
                        for (int i = 0; i < lfn.count; i++) {
                            loc->lfn_clu[i] = lfn.clu[i];
                            loc->lfn_off[i] = lfn.off[i];
                        }
                    }
                }
                kfree(buf);
                return 0;
            }
            fat_lfn_reset(&lfn);
        }
        kfree(buf);
        clu = fat_get_next_clu(clu);
    }
    return -1;
}

static int fat_loc_erase(const fat_loc* loc) {
    uint32 cur = (uint32)-1;
    uint8* buf = NULL;
    int rc = 0;

    for (int i = 0; i <= loc->lfn_count; i++) {
        uint32 c = (i < loc->lfn_count) ? loc->lfn_clu[i] : loc->clu;
        uint32 o = (i < loc->lfn_count) ? loc->lfn_off[i] : loc->off;
        if (c != cur) {
            if (buf) {
                if (ide_write_sectors(DRIVE, g_fat_bpb->sectors_per_cluster, FAT_ClusterToLba(cur), buf) != 0) rc = -1;
                kfree(buf);
            }
            buf = load_cluster(c);
            if (!buf) return -1;
            cur = c;
        }
        buf[o] = 0xE5;
    }
    if (buf) {
        if (ide_write_sectors(DRIVE, g_fat_bpb->sectors_per_cluster, FAT_ClusterToLba(cur), buf) != 0) rc = -1;
        kfree(buf);
    }
    return rc;
}

void fat_dir_ls(uint32 cluster) {
    uint32 cluster_size = g_fat_bpb->sectors_per_cluster * g_fat_bpb->bytes_per_sector;
    fat_lfn_state lfn;
    fat_lfn_reset(&lfn);

    uint32 clu = cluster;
    BOOL done = FALSE;
    while (!done && clu >= 2 && clu < 0x0FFFFFF8) {
        uint8* buf = load_cluster(clu);
        if (!buf) {
            kprint("[FAT32] Failed to load cluster %d in fat_dir_ls\n", clu);
            return;
        }
        for (uint32 off = 0; off < cluster_size; off += 32) {
            uint8 first = buf[off];
            uint8 attr = buf[off + OFFSET_ATTRIB];

            if (first == 0x00) {
                kprint("\nEnd of directory.");
                kprint("\n");
                done = TRUE;
                break;
            }
            if (first == 0xE5) { fat_lfn_reset(&lfn); continue; }
            if ((attr & FLAG_LFN) == FLAG_LFN) {
                fat_lfn_feed(&lfn, buf + off, clu, off);
                continue;
            }
            if (attr & 0x08) { fat_lfn_reset(&lfn); continue; }

            if (valid_lfn(&lfn, buf + off)) {
                kprint("\n%s", lfn.name);
            } else {
                char sfn[12];
                memcpy(sfn, buf + off, 11);
                sfn[11] = '\0';
                kprint("\n%s", sfn);
            }
            fat_lfn_reset(&lfn);
        }
        kfree(buf);
        if (done) break;
        clu = fat_get_next_clu(clu);
    }
}

#define LS_BUFFER_SIZE 8192

char* get_ls(const char* path) {
    FAT_dirent* dirent = fat_find_file(path);
    if (!dirent) {
        char* buf = kmalloc(128);
        strcpy(buf, "dir not found: ");
        strcat(buf, path);
        return buf;
    }
    if (!(dirent->Attributes & 0x10)) {
        char* buf = kmalloc(128);
        strcpy(buf, "Not a directory: ");
        strcat(buf, path);
        kfree(dirent);
        return buf;
    }

    uint32 cluster = (dirent->FirstClusterHigh << 16) | dirent->FirstClusterLow;
    kfree(dirent);

    FAT_DirList* list = fat_get_dir_ls(cluster);
    if (!list) {
        char* buf = kmalloc(128);
        strcpy(buf, "Failed to read directory: ");
        strcat(buf, path);
        return buf;
    }

    char* out = kmalloc(LS_BUFFER_SIZE);
    if (!out) {
        kfree(list->entries);
        kfree(list);
        return NULL;
    }
    out[0] = '\0';

    append_str(out, "DIR: ");
    append_str(out, path);
    append_str(out, "\n>>>\n");

    for (uint32 i = 0; i < list->count; i++) {
        FAT_FileEntry* entry = &list->entries[i];
        append_str(out, entry->name);

        if (!(entry->attributes & 0x10)) {
            append_str(out, " (");
            append_int(out, entry->size);
            append_str(out, " bytes)");
        } else {
            char* ext = strrchr(entry->name, '.');
            if (ext != NULL && strcmp(ext, ".pebble") == 0) {
                append_str(out, " [PEBBLE]");
            } else {
                append_str(out, " [dir]");
            }
        }

        append_str(out, "\n");
    }

    kfree(list->entries);
    kfree(list);

    return out;
}

void make_sfn(const char *src, char dest[12]) {
    memset(dest, ' ', 11);
    dest[11] = '\0';

    const char *dot = strchr(src, '.');

    int i = 0;

    while (*src && src != dot && i < 8) {
        dest[i++] = upper(*src++);
    }

    if (dot) {
        src = dot + 1;
        int j = 8;
        int k = 0;

        while (*src && k < 3) {
            dest[j++] = upper(*src++);
            k++;
        }
    }
}

FAT_dirent* fat_find_in_dir(char* fname, int cluster) {
    FAT_dirent* dirent = kmalloc(sizeof(FAT_dirent));
    if (!dirent) return NULL;
    if (fat_locate((uint32)cluster, fname, NULL, dirent) != 0) {
        kfree(dirent);
        return NULL;
    }
    return dirent;
}

static uint32 fat_get_parent_cluster(const char* path) {
    if (!path || path[0] != '/') return (uint32)-1;
    if (strcmp(path, "/") == 0) return 2;

    const char* last = strrchr(path, '/');
    if (last == path) return 2;

    int len = last - path;
    char* parent_path = kmalloc(len + 1);
    memcpy(parent_path, path, len);
    parent_path[len] = '\0';

    FAT_dirent* dirent = fat_find_file(parent_path);
    kfree(parent_path);

    if (!dirent) return (uint32)-1;
    if (!(dirent->Attributes & 0x10)) {
        kfree(dirent);
        return (uint32)-1;
    }

    uint32 clu = (dirent->FirstClusterHigh << 16) | dirent->FirstClusterLow;
    kfree(dirent);
    return clu;
}

static const char* fat_get_last_segment(const char* path) {
    if (!path) return NULL;
    const char* last_slash = strrchr(path, '/');
    if (!last_slash) return path;
    return last_slash + 1;
}

static uint32 fat_find_free_slot(uint32 dir_cluster, int* out_offset) {
    uint32 cluster_size = g_fat_bpb->sectors_per_cluster * g_fat_bpb->bytes_per_sector;
    uint32 current_clu = dir_cluster;
    
    while (current_clu >= 2 && current_clu < 0x0FFFFFF8) {
        uint8* buf = load_cluster(current_clu);
        for (uint32 off = 0; off < cluster_size; off += 32) {
            if (buf[off] == 0x00 || buf[off] == 0xE5) {
                *out_offset = off;
                kfree(buf);
                return current_clu;
            }
        }
        kfree(buf);
        
        uint32 next = fat_get_next_clu(current_clu);
        if (next >= 0x0FFFFFF8) {
            // extend dir
            uint32 new_clu = fat_find_free_cluster();
            if (new_clu == (uint32)-1) return (uint32)-1;
            
            if (fat_set_entry(current_clu, new_clu) != 0 || fat_set_entry(new_clu, 0x0FFFFFFF) != 0)
                return (uint32)-1;
            
            uint8* empty = kmalloc(cluster_size);
            if (!empty) return (uint32)-1;
            memset(empty, 0, cluster_size);
            int wres = ide_write_sectors(DRIVE, g_fat_bpb->sectors_per_cluster, FAT_ClusterToLba(new_clu), empty);
            kfree(empty);
            if (wres != 0) {
                kprint("[FAT32] fat_find_free_slot: failed to write new cluster %d (err %d)\n", new_clu, wres);
                return (uint32)-1;
            }
            
            *out_offset = 0;
            return new_clu;
        }
        current_clu = next;
    }
    return (uint32)-1;
}

FAT_dirent* fat_find_file(const char* path) {
    kprint("[FAT] src path: '%s'\n", path);
    uint32 current_cluster = 2;
    FAT_dirent* dirent = NULL;

    if (strcmp(path, "/") == 0) {
        dirent = kmalloc(sizeof(FAT_dirent));
        if (dirent) {
            memset(dirent, 0, sizeof(FAT_dirent));
            dirent->Attributes = 0x10;
            dirent->FirstClusterLow = 2;
            dirent->FirstClusterHigh = 0;
        }
        kprint("[FAT] found root!\n");
        return dirent;
    }

    char* path_copy = kmalloc(strlen(path) + 1);
    if (!path_copy) return NULL;
    strcpy(path_copy, path);

    char* seg_start = path_copy;
    if (*seg_start == '/') seg_start++;

    char* seg_end = seg_start;
    while (*seg_start != '\0') {
        while (*seg_end != '\0' && *seg_end != '/') seg_end++;
        char temp = *seg_end;
        *seg_end = '\0';

        // kprint("[FAT] Searching segment: '%s' in cluster %d\n", seg_start, current_cluster);
        if (dirent) {
            kfree(dirent);
            dirent = NULL;
        }
        dirent = fat_find_in_dir(seg_start, current_cluster);

        if (dirent == NULL) {
            kprint("[FAT] seg '%s' NOT found.\n", seg_start);
            kfree(path_copy);
            return NULL;
        }

        // kprint("[FAT] Segment '%s' found. Attributes: 0x%x\n", seg_start, dirent->Attributes);

        if ((dirent->Attributes & 0x10) && (temp != '\0')) {
            current_cluster = (dirent->FirstClusterHigh << 16) | dirent->FirstClusterLow;
            //kprint("[FAT] Moving to next directory cluster: %d\n", current_cluster);
        } else if (!(dirent->Attributes & 0x10) && (temp != '\0')) {
            kprint("[FAT] found '%s' but more path segments remain\n", seg_start);
            kfree(dirent);
            kfree(path_copy);
            return NULL;
        }

        *seg_end = temp;
        if (temp != '\0') {
            seg_start = seg_end + 1;
            seg_end = seg_start;
        } else { seg_start = seg_end; }
    }

    kfree(path_copy);
    kprint("[FAT] ret dirent for '%s'\n", path);
    return dirent;
}

char* fat_read_file(char* fpath) {
    kprint("[FAT] read: '%s'\n", fpath);
    FAT_dirent* dirent = fat_find_file(fpath);
    if (!dirent) {
        kprint("[FAT] dirent NULL for '%s'\n", fpath);
        return NULL;
    }

    uint32 file_clu = (dirent->FirstClusterHigh << 16) | dirent->FirstClusterLow;
    uint32 file_size = dirent->Size;
    kfree(dirent);

    kprint("[FAT] '%s' (cluster: %d, size: %d)\n", fpath, file_clu, file_size);

    if (file_size == 0) {
        char* empty = kmalloc(1);
        if (!empty) return NULL;
        empty[0] = '\0';
        kprint("[FAT] '%s' is empty!\n", fpath);
        return empty;
    }


    char* file_buf = kmalloc(file_size + 1);
    if (!file_buf) return NULL;
    file_buf[file_size] = '\0';

    uint32 cluster_size = g_fat_bpb->sectors_per_cluster * g_fat_bpb->bytes_per_sector;
    char* current_pos = file_buf;
    uint32 bytes_left = file_size;

    uint8* cluster_temp = (uint8*)kmalloc(cluster_size);
    if (!cluster_temp) {
        kfree(file_buf);
        return NULL;
    }

    while (bytes_left > 0 && (int)file_clu != -1) {
        uint32 bytes_to_read = bytes_left > cluster_size ? cluster_size : bytes_left;
        
        if (bytes_to_read == cluster_size) {
            ide_read_cluster_into_buffer(file_clu, (uint8*)current_pos);
        } else { //partial !bufov
            ide_read_cluster_into_buffer(file_clu, cluster_temp);
            memcpy(current_pos, cluster_temp, bytes_to_read);
        }
        
        current_pos += bytes_to_read;
        bytes_left -= bytes_to_read;
        if (bytes_left > 0)
            file_clu = fat_get_next_clu(file_clu);
    }
    kfree(cluster_temp);
    kprint("[FAT] finished reading '%s'.\n", fpath);
    return file_buf;
}

int fat_read_file_offset(uint32 start_cluster, uint32 offset, uint32 size, void* buffer) {
    if (start_cluster < 2) return -1;
    
    uint32 cluster_size = g_fat_bpb->sectors_per_cluster * g_fat_bpb->bytes_per_sector;
    uint32 clusters_to_skip = offset / cluster_size;
    uint32 offset_in_cluster = offset % cluster_size;
    
    uint32 current_clu = start_cluster;
    for (uint32 i = 0; i < clusters_to_skip; i++) {
        current_clu = fat_get_next_clu(current_clu);
        if (current_clu == (uint32)-1) return -1;
    }
    
    uint32 bytes_read = 0;
    uint8* cluster_temp = (uint8*)kmalloc(cluster_size);
    if (!cluster_temp) return -1;
    
    while (bytes_read < size && current_clu != (uint32)-1) {
        if (fat_read_cluster(current_clu, cluster_temp) != 0) {
            kfree(cluster_temp);
            return -1;
        }
        
        uint32 to_copy = cluster_size - offset_in_cluster;
        if (bytes_read + to_copy > size) to_copy = size - bytes_read;
        
        memcpy((uint8*)buffer + bytes_read, cluster_temp + offset_in_cluster, to_copy);
        
        bytes_read += to_copy;
        offset_in_cluster = 0; 
        if (bytes_read < size)
            current_clu = fat_get_next_clu(current_clu);
    }
    
    kfree(cluster_temp);
    return (int)bytes_read;
}

void fat_ls(const char* path) {
    FAT_dirent* dirent = fat_find_file(path);
    if (!dirent) {
        printf("\nDirectory not found: %s\n", path);
        return;
    }
    if (!(dirent->Attributes & 0x10)) {
        printf("\nNot a directory: %s\n", path);
        kfree(dirent);
        return;
    }
    uint32 dir_cluster = (dirent->FirstClusterHigh << 16) | dirent->FirstClusterLow;
    kfree(dirent);

    printf("\nDIR: %s\n", path);
    printf(">>>\n");
    fat_dir_ls(dir_cluster);
    printf("\n");
}

void fat_init() {
    g_fat_bpb = fat_read_bpb();
    if (!g_fat_bpb) {
        kprint("[FAT32] Failed to read BPB!\n");
        return;
    }

    g_bytes_per_sector = g_fat_bpb->bytes_per_sector;
    if (g_bytes_per_sector == 0) g_bytes_per_sector = 512;

    g_DataSectionLBA = g_fat_bpb->reserved_sector_count + g_fat_bpb->table_size_32 * g_fat_bpb->table_count;

    fat_ls("/");
}

uint64 fat_get_free_space() {
    if (!g_fat_bpb || g_fat_bpb->sectors_per_cluster == 0) return 0;

    uint64 free_clusters = 0;
    if (g_fat_bpb->total_sectors_32 < g_DataSectionLBA) return 0;

    uint32 total_clusters = (g_fat_bpb->total_sectors_32 - g_DataSectionLBA) / g_fat_bpb->sectors_per_cluster;
    if (total_clusters > 0x1000000) total_clusters = 0x1000000; 

    for (uint32 i = 2; i < total_clusters; i++) {
        if (fat_get_entry(i) == 0) {
            free_clusters++;
        }
    }

    return free_clusters * (uint64)g_fat_bpb->sectors_per_cluster * (uint64)g_fat_bpb->bytes_per_sector;
}

#define MAX_DIRENTS 256

static inline char tolower(char c) {
    if (c >= 'A' && c <= 'Z') {
        return c + ('a' - 'A');
    }
    return c;
}

FAT_DirList* fat_get_dir_ls(uint32 cluster) {
    FAT_DirList* dir_list = (FAT_DirList*)kmalloc(sizeof(FAT_DirList));
    if (!dir_list) return NULL;

    dir_list->entries = (FAT_FileEntry*)kmalloc(sizeof(FAT_FileEntry) * MAX_DIRENTS);
    if (!dir_list->entries) {
        kprint("[FAT32] failed to allocate FAT_FileEntry\n");
        kfree(dir_list);
        return NULL;
    }
    dir_list->count = 0;

    uint32 cluster_size = g_fat_bpb->sectors_per_cluster * g_fat_bpb->bytes_per_sector;
    fat_lfn_state lfn;
    fat_lfn_reset(&lfn);

    BOOL done = FALSE;
    BOOL first_cluster = TRUE;
    uint32 clu = cluster;
    while (!done && clu >= 2 && clu < 0x0FFFFFF8) {
        uint8* buf = load_cluster(clu);
        if (!buf) {
            kprint("[FAT32] failed to load cluster %d for directory listing.\n", clu);
            if (first_cluster) {
                kfree(dir_list->entries);
                kfree(dir_list);
                return NULL;
            }
            break;
        }
        first_cluster = FALSE;

        for (uint32 off = 0; off < cluster_size; off += 32) {
            uint8 first = buf[off];
            uint8 attr = buf[off + OFFSET_ATTRIB];

            if (first == 0x00) { done = TRUE; break; }
            if (first == 0xE5) { fat_lfn_reset(&lfn); continue; }
            if ((attr & FLAG_LFN) == FLAG_LFN) {
                fat_lfn_feed(&lfn, buf + off, clu, off);
                continue;
            }
            if (attr & 0x08) { fat_lfn_reset(&lfn); continue; } //vol

            if (dir_list->count >= MAX_DIRENTS) {
                kprint("[FAT32] Max file entries reached for directory listing.\n");
                done = TRUE;
                break;
            }

            FAT_dirent* entry = (FAT_dirent*)(buf + off);
            FAT_FileEntry* file_entry = &dir_list->entries[dir_list->count];

            if (valid_lfn(&lfn, buf + off)) {
                strncpy(file_entry->name, lfn.name, MAX_FILENAME_LEN);
            } else {
                char sfn_name[9];
                char sfn_ext[4];
                int name_len = 0, ext_len = 0;
                for (int i = 0; i < 8 && entry->Name[i] != ' '; i++)
                    sfn_name[name_len++] = tolower(entry->Name[i]);
                sfn_name[name_len] = '\0';
                for (int i = 8; i < 11 && entry->Name[i] != ' '; i++)
                    sfn_ext[ext_len++] = tolower(entry->Name[i]);
                sfn_ext[ext_len] = '\0';

                strncpy(file_entry->name, sfn_name, MAX_FILENAME_LEN);
                if (ext_len > 0) {
                    strncat(file_entry->name, ".", MAX_FILENAME_LEN - strlen(file_entry->name) - 1);
                    strncat(file_entry->name, sfn_ext, MAX_FILENAME_LEN - strlen(file_entry->name) - 1);
                }
            }
            file_entry->name[MAX_FILENAME_LEN - 1] = '\0';

            file_entry->cluster = (entry->FirstClusterHigh << 16) | entry->FirstClusterLow;
            file_entry->size = entry->Size;
            file_entry->attributes = entry->Attributes;
            dir_list->count++;
            fat_lfn_reset(&lfn);
        }
        kfree(buf);
        if (done) break;
        clu = fat_get_next_clu(clu);
    }
    return dir_list;
}

uint32 fat_get_namespace_generation(void) {
    return g_fat_namespace_gen;
}

uint32 fat_get_content_generation(void) {
    return g_fat_content_gen;
}


static uint32 find_free_run(uint32 dir_cluster, int count, int* out_offset) {
    uint32 cluster_size = g_fat_bpb->sectors_per_cluster * g_fat_bpb->bytes_per_sector;

    if (count <= 0 || (uint32)count > cluster_size / 32) return (uint32)-1;
    uint32 current_clu = dir_cluster;
    
    while (current_clu >= 2 && current_clu < 0x0FFFFFF8) {
        uint8* buf = load_cluster(current_clu);
        if (!buf) return (uint32)-1;
        int consecutive = 0;
        int first_off = -1;

        for (uint32 off = 0; off < cluster_size; off += 32) {
            if (buf[off] == 0x00 || buf[off] == 0xE5) {
                if (consecutive == 0) first_off = off;
                consecutive++;
                if (consecutive == count) {
                    *out_offset = first_off;
                    kfree(buf);
                    return current_clu;
                }
            } else {
                consecutive = 0;
            }
        }
        uint32 next = fat_get_next_clu(current_clu);
        if (next >= 0x0FFFFFF8) {
            for (uint32 off = 0; off < cluster_size; off += 32) {
                if (buf[off] == 0x00) buf[off] = 0xE5;
            }
            int cres = ide_write_sectors(DRIVE, g_fat_bpb->sectors_per_cluster, FAT_ClusterToLba(current_clu), buf);
            kfree(buf);
            if (cres != 0) return (uint32)-1;

            uint32 new_clu = fat_find_free_cluster();
            if (new_clu == (uint32)-1) return (uint32)-1;
            
            if (fat_set_entry(current_clu, new_clu) != 0 || fat_set_entry(new_clu, 0x0FFFFFFF) != 0)
                return (uint32)-1;
            
            uint8* empty = kmalloc(cluster_size);
            if (!empty) return (uint32)-1;
            memset(empty, 0, cluster_size);
            int wres = ide_write_sectors(DRIVE, g_fat_bpb->sectors_per_cluster, FAT_ClusterToLba(new_clu), empty);
            kfree(empty);
            if (wres != 0) {
                kprint("[FAT32] find_free_run: failed to write new cluster %d (err %d)\n", new_clu, wres);
                return (uint32)-1;
            }
            
            current_clu = new_clu;
        } else {
            kfree(buf);
            current_clu = next;
        }
    }
    return (uint32)-1;
}

static BOOL has_sfn(uint32 parent_clu, const char* sfn, const fat_loc* ignore) {
    uint32 cluster_size = g_fat_bpb->sectors_per_cluster * g_fat_bpb->bytes_per_sector;
    uint32 clu = parent_clu;
    while (clu >= 2 && clu < 0x0FFFFFF8) {
        uint8* buf = load_cluster(clu);
        if (!buf) return TRUE;
        for (uint32 off = 0; off < cluster_size; off += 32) {
            uint8 first = buf[off];
            uint8 attr = buf[off + OFFSET_ATTRIB];
            if (first == 0x00) { kfree(buf); return FALSE; }
            if (first == 0xE5) continue;
            if ((attr & FLAG_LFN) == FLAG_LFN) continue;
            if (ignore && clu == ignore->clu && off == ignore->off) continue;
            if (memcmp(buf + off, sfn, 11) == 0) { kfree(buf); return TRUE; }
        }
        kfree(buf);
        clu = fat_get_next_clu(clu);
    }
    return FALSE;
}

static BOOL sfn_render_as(const char* sfn, const char* name) {
    char disp[13];
    int n = 0;
    for (int i = 0; i < 8 && sfn[i] != ' '; i++) disp[n++] = fat_lower(sfn[i]);
    if (sfn[8] != ' ') {
        disp[n++] = '.';
        for (int i = 8; i < 11 && sfn[i] != ' '; i++) disp[n++] = fat_lower(sfn[i]);
    }
    disp[n] = '\0';
    return strcmp(disp, name) == 0;
}

static int new_sfn(uint32 parent_clu, const char* name, char* sfn, BOOL* need_lfn, const fat_loc* ignore) {
    if (good_boy(name, sfn)) {
        if (has_sfn(parent_clu, sfn, ignore)) return -1;
        *need_lfn = !sfn_render_as(sfn, name);
        return 0;
    }

    const char* dot = strrchr(name, '.');
    if (dot == name) dot = NULL; // not extension

    char base[9], ext[4];
    int bl = 0, el = 0;
    for (const char* p = name; *p && p != dot; p++) {
        char c = fat_upper(*p);
        if (c == ' ' || c == '.') continue;
        if (!valid_char(c)) c = '_';
        if (bl < 8) base[bl++] = c;
    }
    if (dot) {
        for (const char* p = dot + 1; *p; p++) {
            char c = fat_upper(*p);
            if (c == ' ' || c == '.') continue;
            if (!valid_char(c)) c = '_';
            if (el < 3) ext[el++] = c;
        }
    }
    if (bl == 0) base[bl++] = '_';

    for (uint32 n = 1; n < 1000000; n++) {
        char tail[8];
        int tl = 0;
        char digits[8];
        int dl = 0;
        for (uint32 v = n; v > 0; v /= 10) digits[dl++] = (char)('0' + v % 10);
        tail[tl++] = '~';
        while (dl > 0) tail[tl++] = digits[--dl];

        int keep = 8 - tl;
        if (keep > bl) keep = bl;

        memset(sfn, ' ', 11);
        memcpy(sfn, base, keep);
        memcpy(sfn + keep, tail, tl);
        if (el > 0) memcpy(sfn + 8, ext, el);

        if (!has_sfn(parent_clu, sfn, ignore)) {
            *need_lfn = TRUE;
            return 0;
        }
    }
    return -1;
}

static int fat_add_entry(uint32 parent_clu, const char* name, const FAT_dirent* proto, const fat_loc* ignore) {
    int name_len = strlen(name);
    if (name_len == 0 || name_len > 255 || name_len >= MAX_FILENAME_LEN) return -1;

    char sfn[11];
    BOOL need_lfn = FALSE;
    if (new_sfn(parent_clu, name, sfn, &need_lfn, ignore) != 0) return -1;

    int lfn_count = need_lfn ? (name_len + 12) / 13 : 0;
    int total_slots = lfn_count + 1;

    int slot_off;
    uint32 slot_clu = find_free_run(parent_clu, total_slots, &slot_off);
    if (slot_clu == (uint32)-1) return -1;

    uint8* buf = load_cluster(slot_clu);
    if (!buf) return -1;
    uint8 crc = lfn_chksum((uint8*)sfn);

    for (int i = 0; i < lfn_count; i++) {
        uint8* e = buf + slot_off + i * 32;
        uint32 ord = lfn_count - i;
        memset(e, 0, 32);
        e[0] = (uint8)(ord | (i == 0 ? 0x40 : 0));
        e[11] = 0x0F; //LFN
        e[13] = crc;
        uint32 start = (ord - 1) * 13;
        for (int j = 0; j < 13; j++) {
            uint32 idx = start + j;
            uint16 c = (idx < (uint32)name_len) ? (uint8)name[idx]
                     : (idx == (uint32)name_len ? 0x0000 : 0xFFFF);
            e[LFN_idxs[j]] = (uint8)(c & 0xFF);
            e[LFN_idxs[j] + 1] = (uint8)(c >> 8);
        }
    }

    FAT_dirent* de = (FAT_dirent*)(buf + slot_off + lfn_count * 32);
    memcpy(de, proto, sizeof(FAT_dirent));
    memcpy(de->Name, sfn, 11);

    uint8 nt_flags = 0;
    if (!need_lfn) {
        for (int i = 0; i < 8; i++) if (sfn[i] >= 'A' && sfn[i] <= 'Z') nt_flags |= 0x08;
        for (int i = 8; i < 11; i++) if (sfn[i] >= 'A' && sfn[i] <= 'Z') nt_flags |= 0x10;
    }
    ((uint8*)de)[12] = nt_flags;

    int wres = ide_write_sectors(DRIVE, g_fat_bpb->sectors_per_cluster, FAT_ClusterToLba(slot_clu), buf);
    kfree(buf);
    if (wres != 0) {
        kprint("[FAT32] fat_add_entry: failed to write dir entry (err %d)\n", wres);
        return -1;
    }
    return 0;
}


int fat_create_file(const char* path) {
    kprint("fat_create_file: path=%s\n", path);
    if (!path || path[0] != '/') return -1;

    uint32 parent_clu = fat_get_parent_cluster(path);
    if (parent_clu == (uint32)-1) return -1;

    const char* filename = fat_get_last_segment(path);
    if (!filename || filename[0] == '\0') return -1;

    FAT_dirent* existing = fat_find_in_dir((char*)filename, parent_clu);
    if (existing) {
        kfree(existing);
        return -1;
    }

    FAT_dirent proto;
    memset(&proto, 0, sizeof(proto));
    proto.Attributes = 0x20;
    int result = fat_add_entry(parent_clu, filename, &proto, NULL);
    if (result == 0) g_fat_namespace_gen++;
    return result;
}

static int fat_write_internal(const char* path, uint32 size, void* ctx, int (*fill_chunk)(void* ctx, uint32 offset, uint32 size, char* buffer)) {
    if (path[0] != '/') return -1;

    uint32 parent_clu = fat_get_parent_cluster(path);
    if (parent_clu == (uint32)-1) return -1;

    const char* filename = fat_get_last_segment(path);
    fat_loc loc;
    FAT_dirent* dirent_copy = kmalloc(sizeof(FAT_dirent));
    if (!dirent_copy) return -1;
    if (fat_locate(parent_clu, filename, &loc, dirent_copy) != 0 ||
        (dirent_copy->Attributes & 0x10)) {
        kfree(dirent_copy);
        return -1;
    }

    uint32 original_total_size = size;
    uint32 cluster_size = g_fat_bpb->sectors_per_cluster * g_fat_bpb->bytes_per_sector;
    uint32 dirent_clu = loc.clu;
    int dirent_off = (int)loc.off;
    //free old
    uint32 current = (dirent_copy->FirstClusterHigh << 16) | dirent_copy->FirstClusterLow;
    while (current >= 2 && current < 0x0FFFFFF8) {
        uint32 nxt = fat_get_next_clu(current);
        if (fat_set_entry(current, 0) != 0) {
            kprint("[FAT32] fat_write_internal: failed to free old cluster %d\n", current);
            kfree(dirent_copy);
            return -1;
        }
        current = nxt;
    }

    uint32 needed = (original_total_size + cluster_size - 1) / cluster_size;
    uint32 first = 0, last = 0;
    uint32 bytes_remaining = original_total_size;
    uint32 offset = 0;

    uint8* wbuf = kmalloc(cluster_size);
    if (!wbuf) {
        kfree(dirent_copy);
        return -1;
    }

    for (uint32 i = 0; i < needed; i++) {
        uint32 nc = fat_find_free_cluster();
        if (nc == (uint32)-1) {
            kfree(wbuf);
            kfree(dirent_copy);
            return -1;
        }
        if (fat_set_entry(nc, 0x0FFFFFFF) != 0) {
            kfree(wbuf);
            kfree(dirent_copy);
            return -1;
        }
        if (i == 0) {
            first = nc;
        } else if (fat_set_entry(last, nc) != 0) {
            kfree(wbuf);
            kfree(dirent_copy);
            return -1;
        }
        last = nc;

        memset(wbuf, 0, cluster_size);
        uint32 to_w = bytes_remaining > cluster_size ? cluster_size : bytes_remaining;
        if (to_w > 0) {
            int read = fill_chunk(ctx, offset, to_w, (char*)wbuf);
            if (read < 0) {
                kfree(wbuf);
                kfree(dirent_copy);
                return -1;
            }
        }

        int wres = ide_write_sectors(DRIVE, g_fat_bpb->sectors_per_cluster, FAT_ClusterToLba(nc), wbuf);
        if (wres != 0) {
            kprint("[FAT32] fat_write_internal: failed to write cluster %d (err %d)\n", nc, wres);
            kfree(wbuf);
            kfree(dirent_copy);
            return -1;
        }
        offset += to_w;
        bytes_remaining -= to_w;
    }

    kfree(wbuf);

    // update dirent
    uint8* final_dir_buf = load_cluster(dirent_clu);
    if (!final_dir_buf) {
        kfree(dirent_copy);
        return -1;
    }
    FAT_dirent* de = (FAT_dirent*)(final_dir_buf + dirent_off);
    de->Size = original_total_size;
    de->FirstClusterHigh = (first >> 16) & 0xFFFF;
    de->FirstClusterLow = first & 0xFFFF;
    int dres = ide_write_sectors(DRIVE, g_fat_bpb->sectors_per_cluster, FAT_ClusterToLba(dirent_clu), final_dir_buf);
    
    kfree(final_dir_buf);
    kfree(dirent_copy);

    if (dres != 0) {
        kprint("[FAT32] fat_write_internal: failed to write updated dir entry (err %d)\n", dres);
        return -1;
    }
    return 0;
}

int fat_write_file_call(const char* path, uint32 size, void* ctx, int (*fill_chunk)(void* ctx, uint32 offset, uint32 size, char* buffer)) {
    g_fat_content_gen++;
    return fat_write_internal(path, size, ctx, fill_chunk);
}

static int fat_write_file_datread(void* ctx, uint32 offset, uint32 size, char* buffer) {
    memcpy(buffer, (const char*)ctx + offset, size);
    return (int)size;
}

int fat_write_file(const char* path, const char* data, uint32 size) {
    return fat_write_file_call(path, size, (void*)data, fat_write_file_datread);
}

int fat_create_dir(const char* path) {
    if (!path || path[0] != '/') return -1;
    FAT_dirent* ex = fat_find_file(path);
    if (ex) { kfree(ex); return 0; }

    uint32 parent_clu = fat_get_parent_cluster(path);
    if (parent_clu == (uint32)-1) return -1;

    const char* dirname = fat_get_last_segment(path);
    if (!dirname || dirname[0] == '\0') return -1;

    uint32 nc = fat_find_free_cluster();
    if (nc == (uint32)-1) return -1;
    if (fat_set_entry(nc, 0x0FFFFFFF) != 0) return -1;

    uint32 cluster_size = g_fat_bpb->sectors_per_cluster * g_fat_bpb->bytes_per_sector;
    uint8* buf = kmalloc(cluster_size);
    if (!buf) { fat_set_entry(nc, 0); return -1; }
    memset(buf, 0, cluster_size);

    FAT_dirent dot; memset(&dot, 0, sizeof(dot));
    memcpy(dot.Name, ". ", 11); dot.Attributes = 0x10;
    dot.FirstClusterHigh = (nc >> 16) & 0xFFFF; dot.FirstClusterLow = nc & 0xFFFF;
    memcpy(buf, &dot, 32);

    FAT_dirent ddot; memset(&ddot, 0, sizeof(ddot));
    memcpy(ddot.Name, ".. ", 11); ddot.Attributes = 0x10;

    uint32 dotdot_clu = (parent_clu == 2) ? 0 : parent_clu;
    ddot.FirstClusterHigh = (dotdot_clu >> 16) & 0xFFFF; ddot.FirstClusterLow = dotdot_clu & 0xFFFF;
    memcpy(buf + 32, &ddot, 32);

    int wres = ide_write_sectors(DRIVE, g_fat_bpb->sectors_per_cluster, FAT_ClusterToLba(nc), buf);
    kfree(buf);
    if (wres != 0) {
        kprint("[FAT32] fat_create_dir: failed to write new dir cluster %d (err %d)\n", nc, wres);
        fat_set_entry(nc, 0);
        return -1;
    }

    FAT_dirent proto;
    memset(&proto, 0, sizeof(proto));
    proto.Attributes = 0x10;
    proto.FirstClusterHigh = (nc >> 16) & 0xFFFF;
    proto.FirstClusterLow = nc & 0xFFFF;

    if (fat_add_entry(parent_clu, dirname, &proto, NULL) != 0) {
        fat_set_entry(nc, 0);
        return -1;
    }
    g_fat_namespace_gen++;
    return 0;
}

int fat_rename_file(const char* old_path, const char* new_path) {
    kprint("fat_rename_file: old=%s, new=%s\n", old_path, new_path);
    if (!old_path || !new_path || old_path[0] != '/' || new_path[0] != '/') return -1;

    uint32 old_parent = fat_get_parent_cluster(old_path);
    uint32 new_parent = fat_get_parent_cluster(new_path);
    if (old_parent == (uint32)-1 || new_parent == (uint32)-1) return -1;

    const char* old_name = fat_get_last_segment(old_path);
    const char* new_name = fat_get_last_segment(new_path);
    if (!old_name || !*old_name || !new_name || !*new_name) return -1;

    fat_loc loc;
    FAT_dirent de;
    if (fat_locate(old_parent, old_name, &loc, &de) != 0) return -1;

    // rewrite if moved!
    if ((de.Attributes & 0x10) && old_parent != new_parent) return -1;

    fat_loc tloc;
    if (fat_locate(new_parent, new_name, &tloc, NULL) == 0 &&
        !(tloc.clu == loc.clu && tloc.off == loc.off)) {
        return -1;
    }

    // protection 100
    if (fat_add_entry(new_parent, new_name, &de, &loc) != 0) return -1;
    g_fat_namespace_gen++;
    return fat_loc_erase(&loc);
}

int fat_append_file(const char* path, const char* data, uint32 size) {
    char* old_data = fat_read_file((char*)path);
    uint32 old_size = 0;
    
    FAT_dirent* de = fat_find_file(path);
    if (de) {
        old_size = de->Size;
        kfree(de);
    }

    uint32 new_size = old_size + size;
    char* new_buffer = kmalloc(new_size);
    if (!new_buffer) {
        if (old_data) kfree(old_data);
        return -1;
    }

    if (old_data) {
        memcpy(new_buffer, old_data, old_size);
        kfree(old_data);
    }
    memcpy(new_buffer + old_size, data, size);

    int res = fat_write_file(path, new_buffer, new_size);
    kfree(new_buffer);
    return res;
}

int fat_delete_file(const char* path) {
    if (!path || path[0] != '/') return -1;

    uint32 parent_clu = fat_get_parent_cluster(path);
    if (parent_clu == (uint32)-1) return -1;

    const char* filename = fat_get_last_segment(path);
    if (!filename || filename[0] == '\0') return -1;

    fat_loc loc;
    FAT_dirent de;
    if (fat_locate(parent_clu, filename, &loc, &de) != 0) return -1;

    uint32 file_clu = ((uint32)de.FirstClusterHigh << 16) | de.FirstClusterLow;
    while (file_clu >= 2 && file_clu < 0x0FFFFFF8) {
        uint32 next = fat_get_next_clu(file_clu);
        if (fat_set_entry(file_clu, 0) != 0) {
            kprint("[FAT32] fat_delete_file: failed to free cluster %d\n", file_clu);
            return -1;
        }
        file_clu = next;
    }
    
    int result = fat_loc_erase(&loc);
    if (result == 0) g_fat_namespace_gen++;
    return result;
}