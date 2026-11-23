#ifndef FILESYSTEM_H
#define FILESYSTEM_H

/* Story times are Korean Standard Time (UTC+9, no daylight saving). */
#define FILESYSTEM_KST_OFFSET_SECONDS (9 * 60 * 60)

int filesystem_prepare_case(const char *case_directory);

#endif
