#define _POSIX_C_SOURCE 200809L

#include "filesystem.h"

#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* One case file and the KST wall-clock time it should show (story.md §4, §10.4). */
typedef struct {
    const char *path;   /* relative to the case directory */
    int year, month, day, hour, minute, second;
} CaseFileTime;

static const CaseFileTime CASE_FILE_TIMES[] = {
    { ".diary.txt",                          2026, 11, 13, 21, 10,  0 },
    { ".guardian_config",                    2026, 11, 12, 23, 30,  0 },
    { "desktop_memo.txt",                    2026, 11, 12, 23, 20,  0 },
    { "Documents/meeting_notes.txt",         2026, 11, 10, 15, 20,  0 },
    { "Documents/todo.txt",                  2026, 11, 12,  9,  0,  0 },
    { "Documents/hangyeol_access_record.txt",2026, 11, 13, 21, 50,  0 }, /* key clue: content says 23:10 */
    { "Documents/audit_draft.txt",           2026, 11, 13, 21, 52, 40 }, /* E-02 */
    { "Messenger/kim_sungyoon_mail.txt",     2026, 11, 13, 17,  0,  0 },
    { "Messenger/kang_minho.txt",            2026, 11, 13, 20, 53,  0 },
    { "Messenger/choi_hyungwoo.txt",         2026, 11, 13, 21, 26,  0 },
    { "Messenger/group_chat.txt",            2026, 11, 13, 21, 31,  0 },
    { "Logs/.guardian.log",                  2026, 11, 13, 21, 52, 40 }, /* E-01 */
    { "Logs/access.log",                     2026, 11, 13, 21, 55,  7 },
    { "Logs/smart_doorlock.log",             2026, 11, 13, 22,  5,  0 }, /* E-03 */
    { "Evidence/account_handover_note.txt",  2026, 11,  3, 10, 30,  0 },
    { "Documents",                           2026, 11, 13, 21, 52, 40 },
    { "Messenger",                           2026, 11, 13, 21, 31,  0 },
    { "Logs",                                2026, 11, 13, 22,  5,  0 },
    { "Evidence",                            2026, 11, 12, 23, 30,  0 },
};

/* Days since 1970-01-01 for a proleptic Gregorian date (Howard Hinnant's days_from_civil). */
static long long days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (unsigned)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}

/* KST wall-clock time -> Unix epoch seconds, independent of the host time zone. */
static time_t kst_to_epoch(const CaseFileTime *t)
{
    long long utc_seconds = days_from_civil(t->year, t->month, t->day) * 86400LL
                          + t->hour * 3600LL + t->minute * 60LL + t->second;
    return (time_t)(utc_seconds - FILESYSTEM_KST_OFFSET_SECONDS);
}

int filesystem_prepare_case(const char *case_directory)
{
    if (!case_directory) {
        errno = EINVAL;
        return -1;
    }

    int dir_fd = open(case_directory, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir_fd < 0) return -1;

    size_t count = sizeof(CASE_FILE_TIMES) / sizeof(CASE_FILE_TIMES[0]);
    for (size_t i = 0; i < count; ++i) {
        struct timespec times[2];
        times[0].tv_sec = kst_to_epoch(&CASE_FILE_TIMES[i]);  /* access time */
        times[0].tv_nsec = 0;
        times[1] = times[0];                                   /* modification time */

        if (utimensat(dir_fd, CASE_FILE_TIMES[i].path, times, AT_SYMLINK_NOFOLLOW) < 0) {
            int saved = errno;
            close(dir_fd);
            errno = saved;
            return -1;
        }
    }

    close(dir_fd);
    return 0;
}
