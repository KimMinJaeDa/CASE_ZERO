#define _POSIX_C_SOURCE 200809L
#ifndef _DEFAULT_SOURCE
#define _DEFAULT_SOURCE
#endif

#include "timeline.h"
#include "filesystem.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define TIMELINE_DEPTH_MAX 8

typedef struct {
    TimelineEntry *entries;
    size_t capacity;
    size_t count;
    int include_evidence;
} Collector;

static int walk(int dir_fd, const char *prefix, int depth, Collector *collector)
{
    if (depth > TIMELINE_DEPTH_MAX) return 0;
    int scan_fd = dup(dir_fd);
    DIR *dir = scan_fd >= 0 ? fdopendir(scan_fd) : NULL;
    if (!dir) {
        if (scan_fd >= 0) close(scan_fd);
        return -1;
    }

    struct dirent *entry;
    int status = 0;
    while ((entry = readdir(dir)) != NULL) {
        const char *name = entry->d_name;
        if (name[0] == '.') continue;  /* hidden component: never listed (interfaces.md 6.1) */

        char path[TIMELINE_PATH_MAX];
        int written = snprintf(path, sizeof(path), "%s%s%s", prefix, prefix[0] ? "/" : "", name);
        if (written < 0 || (size_t)written >= sizeof(path)) continue;

        struct stat st;
        if (fstatat(dir_fd, name, &st, AT_SYMLINK_NOFOLLOW) < 0) continue;

        if (S_ISDIR(st.st_mode)) {
            if (!collector->include_evidence && depth == 0 && strcmp(name, "Evidence") == 0)
                continue;
            int child = openat(dir_fd, name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
            if (child < 0) continue;
            status = walk(child, path, depth + 1, collector);
            close(child);
            if (status < 0) break;
        } else if (S_ISREG(st.st_mode) && collector->count < collector->capacity) {
            TimelineEntry *out = &collector->entries[collector->count++];
            snprintf(out->path, sizeof(out->path), "%s", path);
            out->modified = st.st_mtime;
        }
    }
    closedir(dir);
    return status;
}

static int compare_entries(const void *left, const void *right)
{
    const TimelineEntry *a = left, *b = right;
    if (a->modified != b->modified) return a->modified < b->modified ? -1 : 1;
    return strcmp(a->path, b->path);
}

int timeline_build(const char *case_directory, int include_evidence,
                   TimelineEntry *entries, size_t capacity)
{
    if (!case_directory || (!entries && capacity)) {
        errno = EINVAL;
        return -1;
    }
    int root = open(case_directory, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (root < 0) return -1;

    Collector collector = { entries, capacity, 0, include_evidence };
    int status = walk(root, "", 0, &collector);
    int saved = errno;
    close(root);
    if (status < 0) {
        errno = saved;
        return -1;
    }
    qsort(entries, collector.count, sizeof(*entries), compare_entries);
    return (int)collector.count;
}

void timeline_format_kst(time_t value, char *out, size_t out_size)
{
    struct tm tm_value;
    time_t shifted = value + FILESYSTEM_KST_OFFSET_SECONDS;
    if (!out_size) return;
    if (!gmtime_r(&shifted, &tm_value) ||
        !strftime(out, out_size, "%Y-%m-%d %H:%M:%S KST", &tm_value))
        snprintf(out, out_size, "?");
}
