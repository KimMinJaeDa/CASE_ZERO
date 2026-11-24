#ifndef TIMELINE_H
#define TIMELINE_H

/* B internal module: builds the case timeline from file metadata (B-27, B-28, B-30). */

#include <stddef.h>
#include <time.h>

#define TIMELINE_PATH_MAX 256

typedef struct {
    char path[TIMELINE_PATH_MAX];  /* relative to the case directory */
    time_t modified;               /* st_mtime (Unix epoch) */
} TimelineEntry;

/*
 * Collect every regular file under case_directory, sorted oldest first by mtime
 * (paths with any component starting with '.' are skipped)
 * (ties sorted by path). Evidence/ is skipped unless include_evidence is nonzero.
 * Writes at most capacity entries; returns the number written, or -1 on error.
 */
int timeline_build(const char *case_directory, int include_evidence,
                   TimelineEntry *entries, size_t capacity);

/* Format an entry time as "YYYY-MM-DD HH:MM:SS KST" regardless of the host TZ. */
void timeline_format_kst(time_t value, char *out, size_t out_size);

#endif
