#define _POSIX_C_SOURCE 200809L
#define _GNU_SOURCE
#include "shell.h"
#include "filesystem.h"
#include "evidence.h"
#include "timeline.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <limits.h>
#include <poll.h>
#include <signal.h>
#include <ncurses.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

#define PATH_CAP 1024
#define INPUT_CAP 2048
#define ARG_COUNT 8
#define HISTORY_CAP 128
#define LINE_CAP 256
#define DIR_ENTRY_LIMIT 4096
/* Smallest terminal the Shell screens draw on; below it they show a resize notice. */
#define SHELL_MIN_LINES 20
#define SHELL_MIN_COLS 80

/* Most bytes one pipeline stage may write into its output pipe, and into the error pipe. */
#define PIPE_OUTPUT_CAP (256 * 1024)
#define PIPE_ERROR_CAP (16 * 1024)

/*
 * Where a pipeline stage writes instead of the history (child process only). Output rows go
 * to out_fd, error and usage lines to err_fd (like stdout and stderr), one row per line.
 */
typedef struct {
    int out_fd;
    int err_fd;
    size_t out_bytes;
    size_t err_bytes;
    bool out_stopped;   /* write failed (EPIPE: the next stage ended) or PIPE_OUTPUT_CAP reached */
    bool err_stopped;
} PipeOutput;

typedef struct {
    char rows[HISTORY_CAP][LINE_CAP];
    size_t first;
    size_t count;
    bool dropped_oldest;
    PipeOutput *pipe;   /* NULL: rows go to the screen history (always, outside a pipeline) */
} History;

typedef struct {
    char values[ARG_COUNT][PATH_CAP];
    size_t count;
} Arguments;

/* Player command that registers a file as evidence (B decides the name). */
#define REGISTER_COMMAND "register"
#define EVIDENCE_DIR "Evidence"
#define FINAL_NOTE_PATH "Evidence/account_handover_note.txt"
#define WRONG_EVIDENCE_MESSAGE "다른 증거를 등록해 주세요."
#define ACCESS_RECORD_PATH "Documents/hangyeol_access_record.txt"
#define ACCESS_RECORD_HINT "Guardian: 이 파일의 수정 시각을 확인해 보십시오."
#define RESIZE_CANCEL_MESSAGE "입력이 취소되었습니다."
#define UNLOCK_APPROVED_MESSAGE "Guardian: 침입 경위가 확인되었습니다. Evidence 봉인을 해제합니다."
/* Consecutive non-resize ERR results from getnstr() before shell_run() gives up. */
#define INPUT_ERROR_LIMIT 100

/* Shown once when shell_run() starts. "" is a blank line. */
static const char *const SHELL_INTRO_LINES[] = {
    "[ 조사 시스템 안내 ]",
    "",
    "피해자의 컴퓨터에 접속했습니다.",
    "저장된 파일을 살펴보며 사건의 단서를 찾으십시오.",
    "파일의 내용뿐 아니라, 언제 수정되었는지도 단서가 됩니다.",
    "숨김 파일은 ls -a로 볼 수 있습니다.",
    "",
    "중요한 파일을 찾았다면 증거로 등록하십시오.",
    "  " REGISTER_COMMAND " 파일경로",
    "등록한 파일은 Guardian이 증거 여부를 판정하며,",
    "결과는 수사 노트에서 확인할 수 있습니다.",
    "",
    "증거를 두 개 이상 등록하면 relate로",
    "증거 사이의 연결 고리를 볼 수 있습니다.",
    "",
    "충분한 증거를 확보하면",
    "보호된 Evidence 영역이 열립니다.",
    "사용할 수 있는 명령어는 help로 확인하십시오.",
};

/* Which case file proves which required evidence ID (B internal, B-21). */
typedef struct {
    const char *path;  /* normalized path from the case root */
    const char *id;
} EvidenceFile;

static const EvidenceFile EVIDENCE_FILES[] = {
    { "Logs/.guardian.log",        "E-01" },
    { "Documents/audit_draft.txt", "E-02" },
    { "Logs/smart_doorlock.log",   "E-03" },
};

/* What the main loop should do after one command. */
typedef enum {
    ACTION_CONTINUE,
    ACTION_EXIT,
    ACTION_NOTE_CLOSED,
    ACTION_QUIT
} ShellAction;

/* Evidence access state (game-internal, never changes Linux permissions). */
static int evidence_access_enabled;

/*
 * Input of a pipeline stage after the first: the read end of the previous stage's pipe.
 * Set only in a pipeline child process; -1 everywhere else. grep, head, tail, and wc read it
 * when they are given no FILE.
 */
static int pipe_input_fd = -1;

/* Case directory of the running shell_run() call (for timeline). */
static const char *shell_case_directory = "";

#define TIMELINE_CAPACITY 128

/* What two registered pieces of evidence say together (relate command). */
typedef struct {
    const char *first;
    const char *second;
    const char *text;
} EvidenceRelation;

static const EvidenceRelation EVIDENCE_RELATIONS[] = {
    { "E-01", "E-02",
      "21:48 Evidence 접근 실패 직후 21:52에 보고서가 수정되었다. 두 기록 모두 minho 계정이 로그인해 있던 시간이다." },
    { "E-01", "E-03",
      "21:48 Evidence 접근 시도는 21:28 비밀번호로 들어온 누군가가 집 안에 있던 시간(21:28~22:05)에 일어났다." },
    { "E-02", "E-03",
      "21:52 보고서 수정은 21:28 비밀번호로 들어온 누군가가 집 안에 있던 시간(21:28~22:05)에 일어났다." },
};

/*
 * Case-insensitive so a case-insensitive filesystem (e.g. a WSL2 checkout under /mnt/c)
 * cannot reach Evidence/ through "evidence/".
 */
static bool path_is_evidence(const char *normalized)
{
    size_t length = strlen(EVIDENCE_DIR);
    return strncasecmp(normalized, EVIDENCE_DIR, length) == 0 &&
           (normalized[length] == '\0' || normalized[length] == '/');
}

/* The options ls accepts: -a / -la / -al. */
static bool is_ls_option(const char *arg)
{
    return strcmp(arg, "-a") == 0 || strcmp(arg, "-la") == 0 || strcmp(arg, "-al") == 0;
}

/* Write all length bytes. Returns false on an error (EPIPE included). */
static bool write_all(int fd, const char *data, size_t length)
{
    size_t done = 0;
    while (done < length) {
        ssize_t amount = write(fd, data + done, length - done);
        if (amount < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        done += (size_t)amount;
    }
    return true;
}

/* Write text (shorter than LINE_CAP) and then '\n'. */
static bool write_row(int fd, const char *text, size_t length)
{
    char row[LINE_CAP + 1];
    memcpy(row, text, length);
    row[length++] = '\n';
    return write_all(fd, row, length);
}

/* Send one row to a pipe, keeping within cap; after a failure or the cap nothing more is sent. */
static void pipe_send(int fd, size_t *bytes, bool *stopped, size_t cap, const char *text,
                      size_t length)
{
    if (*stopped) return;
    if (*bytes + length + 1 > cap) {
        *stopped = true;
        return;
    }
    int saved_errno = errno;
    if (!write_row(fd, text, length)) *stopped = true;
    else *bytes += length + 1;
    errno = saved_errno;
}

static void history_push(History *history, const char *text, size_t length)
{
    if (length >= LINE_CAP) length = LINE_CAP - 1;
    if (history->pipe) {
        PipeOutput *pipe = history->pipe;
        bool was_stopped = pipe->out_stopped;
        pipe_send(pipe->out_fd, &pipe->out_bytes, &pipe->out_stopped, PIPE_OUTPUT_CAP, text,
                  length);
        if (!was_stopped && pipe->out_stopped && pipe->out_bytes + length + 1 > PIPE_OUTPUT_CAP) {
            static const char note[] = "pipe: output limited to 262144 bytes per command";
            pipe_send(pipe->err_fd, &pipe->err_bytes, &pipe->err_stopped, PIPE_ERROR_CAP, note,
                      sizeof(note) - 1);
        }
        return;
    }
    size_t slot;
    if (history->count < HISTORY_CAP) {
        slot = (history->first + history->count) % HISTORY_CAP;
        ++history->count;
    } else {
        slot = history->first;
        history->first = (history->first + 1) % HISTORY_CAP;
        history->dropped_oldest = true;
    }
    memcpy(history->rows[slot], text, length);
    history->rows[slot][length] = '\0';
}

/* Return the largest valid multibyte prefix no longer than length. */
static size_t utf8_prefix(const char *text, size_t length)
{
    mbstate_t state = {0};
    size_t offset = 0;
    while (offset < length) {
        wchar_t wc;
        size_t consumed = mbrtowc(&wc, text + offset, length - offset, &state);
        if (consumed == (size_t)-2) break;
        if (consumed == (size_t)-1) {
            memset(&state, 0, sizeof(state));
            ++offset;
        } else {
            offset += consumed ? consumed : 1;
        }
    }
    return offset;
}

static void history_add_text(History *history, const char *text)
{
    char line[LINE_CAP];
    size_t used = 0;
    for (const char *p = text; *p; ++p) {
        if (*p == '\n') {
            history_push(history, line, used);
            used = 0;
            continue;
        }
        if (*p == '\r') continue;
        if ((unsigned char)*p < 0x20 && *p != '\t') {
            if (used + 1 >= sizeof(line)) {
                size_t split = utf8_prefix(line, used);
                if (!split) split = used;
                history_push(history, line, split);
                memmove(line, line + split, used - split);
                used -= split;
            }
            line[used++] = '?';
        } else if (*p == '\t') {
            for (int i = 0; i < 4; ++i) {
                if (used + 1 >= sizeof(line)) {
                    size_t split = utf8_prefix(line, used);
                    if (!split) split = used;
                    history_push(history, line, split);
                    memmove(line, line + split, used - split);
                    used -= split;
                }
                line[used++] = ' ';
            }
        } else {
            if (used + 1 >= sizeof(line)) {
                size_t split = utf8_prefix(line, used);
                if (!split) split = used;
                history_push(history, line, split);
                memmove(line, line + split, used - split);
                used -= split;
            }
            line[used++] = *p;
        }
    }
    if (used) history_push(history, line, used);
}

static void history_add(History *history, const char *text)
{
    history_add_text(history, text);
}

static void history_printf(History *history, const char *format, ...)
{
    char buffer[PATH_CAP + 512];
    va_list args;
    va_start(args, format);
    int result = vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    if (result < 0) {
        history_add(history, "output formatting error");
        return;
    }
    history_add_text(history, buffer);
}

/*
 * An error or usage line. It goes to the history like history_printf(), except inside a
 * pipeline stage, where it goes to the error pipe so it is shown and not passed on to the
 * next command.
 */
static void history_error(History *history, const char *format, ...)
{
    char buffer[PATH_CAP + 512];
    va_list args;
    va_start(args, format);
    int result = vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    if (result < 0) snprintf(buffer, sizeof(buffer), "output formatting error");
    if (!history->pipe) {
        history_add_text(history, buffer);
        return;
    }
    PipeOutput *pipe = history->pipe;
    char *save = NULL;
    for (char *line = strtok_r(buffer, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        size_t length = strlen(line);
        if (length >= LINE_CAP) length = LINE_CAP - 1;
        pipe_send(pipe->err_fd, &pipe->err_bytes, &pipe->err_stopped, PIPE_ERROR_CAP, line,
                  length);
    }
}

static bool normalize_path(const char *cwd, const char *input, char *out, size_t out_size)
{
    char combined[PATH_CAP * 2];
    int written;
    if (input[0] == '/')
        written = snprintf(combined, sizeof(combined), "%s", input);
    else
        written = snprintf(combined, sizeof(combined), "%s%s%s", cwd,
                           cwd[0] && input[0] ? "/" : "", input);
    if (written < 0 || (size_t)written >= sizeof(combined)) {
        errno = ENAMETOOLONG;
        return false;
    }

    out[0] = '\0';
    char *save = NULL;
    for (char *part = strtok_r(combined, "/", &save); part;
         part = strtok_r(NULL, "/", &save)) {
        if (strcmp(part, ".") == 0 || part[0] == '\0') continue;
        if (strcmp(part, "..") == 0) {
            char *last = strrchr(out, '/');
            if (last) *last = '\0';
            else out[0] = '\0';
            continue;
        }
#ifdef NAME_MAX
        if (strlen(part) > NAME_MAX) {
            errno = ENAMETOOLONG;
            return false;
        }
#endif
        size_t used = strlen(out);
        size_t need = strlen(part) + (used ? 1 : 0);
        if (used + need + 1 > out_size) {
            errno = ENAMETOOLONG;
            return false;
        }
        if (used) strcat(out, "/");
        strcat(out, part);
    }
    return true;
}

/*
 * Resolve each component from the pinned case root without following symlinks.
 * The start is a new open of root_fd's directory, not dup(): a dup shares the directory
 * read offset, so listing the root once would leave the next root listing empty.
 */
static int open_directory_beneath(int root_fd, const char *relative_path)
{
    int current = openat(root_fd, ".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (current < 0) return -1;
    if (!relative_path[0]) return current;

    char path[PATH_CAP];
    int written = snprintf(path, sizeof(path), "%s", relative_path);
    if (written < 0 || (size_t)written >= sizeof(path)) {
        close(current);
        errno = ENAMETOOLONG;
        return -1;
    }
    char *save = NULL;
    for (char *part = strtok_r(path, "/", &save); part;
         part = strtok_r(NULL, "/", &save)) {
        int next = openat(current, part,
                          O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        int saved_errno = errno;
        close(current);
        if (next < 0) {
            errno = saved_errno;
            return -1;
        }
        current = next;
    }
    return current;
}

/* Open the configured case root component by component, rejecting symlinks. */
static int open_case_root(const char *path)
{
    int current = path[0] == '/' ? open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC)
                                 : open(".", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (current < 0) return -1;
    char copy[PATH_CAP];
    int written = snprintf(copy, sizeof(copy), "%s", path);
    if (written < 0 || (size_t)written >= sizeof(copy)) {
        close(current);
        errno = ENAMETOOLONG;
        return -1;
    }
    char *save = NULL;
    for (char *part = strtok_r(copy, "/", &save); part;
         part = strtok_r(NULL, "/", &save)) {
        if (!strcmp(part, ".")) continue;
        if (!strcmp(part, "..")) {
            close(current);
            errno = EPERM;
            return -1;
        }
        int next = openat(current, part,
                          O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        int saved_errno = errno;
        close(current);
        if (next < 0) {
            errno = saved_errno;
            return -1;
        }
        current = next;
    }
    return current;
}

static void print_error(History *history, const char *operation, const char *path)
{
    int saved_errno = errno;
    history_error(history, "%s: %s: %s", operation, path, strerror(saved_errno));
}

static int compare_names(const void *left, const void *right)
{
    const char *const *a = left;
    const char *const *b = right;
    return strcasecmp(*a, *b);
}

static void list_directory(int root_fd, const char *cwd, const char *requested,
                           bool show_hidden, History *history)
{
    char normalized[PATH_CAP];
    if (!normalize_path(cwd, requested, normalized, sizeof(normalized))) {
        print_error(history, "ls", requested);
        return;
    }
    int fd = open_directory_beneath(root_fd, normalized);
    if (fd < 0) {
        print_error(history, "ls", requested[0] ? requested : ".");
        return;
    }
    int scan_fd = dup(fd);
    DIR *dir = scan_fd >= 0 ? fdopendir(scan_fd) : NULL;
    if (!dir) {
        int saved_errno = errno;
        if (scan_fd >= 0) close(scan_fd);
        close(fd);
        errno = saved_errno;
        print_error(history, "ls", requested[0] ? requested : ".");
        return;
    }

    char **names = NULL;
    size_t count = 0, capacity = 0;
    bool limited = false, allocation_failed = false;
    struct dirent *entry;
    int scan_error = 0;
    for (;;) {
        errno = 0;
        entry = readdir(dir);
        if (!entry) {
            scan_error = errno;
            break;
        }
        if (!show_hidden && entry->d_name[0] == '.') continue;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (count == DIR_ENTRY_LIMIT) {
            limited = true;
            break;
        }
        if (count == capacity) {
            size_t next_capacity = capacity ? capacity * 2 : 16;
            char **next = realloc(names, next_capacity * sizeof(*names));
            if (!next) {
                allocation_failed = true;
                break;
            }
            names = next;
            capacity = next_capacity;
        }
        names[count] = strdup(entry->d_name);
        if (!names[count]) {
            allocation_failed = true;
            break;
        }
        ++count;
    }
    closedir(dir);
    if (count > 1) qsort(names, count, sizeof(*names), compare_names);

    if (count == 0) history_add(history, "(empty)");
    for (size_t i = 0; i < count; ++i) {
        struct stat st;
        bool is_dir = fstatat(fd, names[i], &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISDIR(st.st_mode);
        history_printf(history, "%s%s", names[i], is_dir ? "/" : "");
        free(names[i]);
    }
    free(names);
    close(fd);
    if (scan_error) {
        errno = scan_error;
        print_error(history, "ls", requested[0] ? requested : ".");
    }
    if (limited) history_error(history, "%s", "ls: listing limited to 4096 entries");
    if (allocation_failed) history_error(history, "%s", "ls: memory limit reached; listing is partial");
}

static bool require_count(const Arguments *args, size_t minimum, size_t maximum,
                          const char *usage, History *history)
{
    if (args->count >= minimum && args->count <= maximum) return true;
    history_error(history, "usage: %s", usage);
    return false;
}

/* ls [-a] [DIR] (-la and -al mean -a). */
static void ls_command(int root_fd, const char *cwd, const Arguments *args, History *history)
{
    if (!require_count(args, 1, 3, "ls [-a] [DIR]", history)) return;
    bool hidden = false;
    const char *path = "";
    if (args->count == 2) {
        if (args->values[1][0] == '-') {
            if (!is_ls_option(args->values[1])) {
                history_error(history, "ls: unknown option: %s", args->values[1]);
                return;
            }
            hidden = true;
        } else path = args->values[1];
    } else if (args->count == 3) {
        if (!is_ls_option(args->values[1])) {
            history_error(history, "ls: unknown option: %s", args->values[1]);
            return;
        }
        hidden = true;
        path = args->values[2];
    }
    list_directory(root_fd, cwd, path, hidden, history);
}

static bool change_directory(int root_fd, char *cwd, const char *requested, History *history)
{
    char normalized[PATH_CAP];
    const char *path = requested[0] ? requested : "/";
    if (!normalize_path(cwd, path, normalized, sizeof(normalized))) {
        print_error(history, "cd", path);
        return false;
    }
    int fd = open_directory_beneath(root_fd, normalized);
    if (fd < 0) {
        print_error(history, "cd", path);
        return false;
    }
    close(fd);
    memcpy(cwd, normalized, strlen(normalized) + 1);
    return true;
}

static int open_parent_for_path(int root_fd, const char *cwd, const char *requested,
                                char *normalized, const char **basename)
{
    if (!normalize_path(cwd, requested, normalized, PATH_CAP)) return -1;
    if (!normalized[0]) {
        *basename = ".";
        return dup(root_fd);
    }
    char *slash = strrchr(normalized, '/');
    if (!slash) {
        *basename = normalized;
        return dup(root_fd);
    }
    *slash = '\0';
    *basename = slash + 1;
    return open_directory_beneath(root_fd, normalized);
}

/*
 * Output of one display line in LINE_CAP pieces, split at UTF-8 boundaries (the same
 * splitting cat has always used). Feed bytes with text_wrap_put() and end the line with
 * text_wrap_end(); every ended line becomes at least one history row, even an empty one.
 */
typedef struct {
    char line[LINE_CAP];
    size_t used;
} TextWrap;

static void text_wrap_put(History *history, TextWrap *wrap, const char *text, size_t length)
{
    for (size_t i = 0; i < length; ++i) {
        if (wrap->used + 1 >= sizeof(wrap->line)) {
            size_t split = utf8_prefix(wrap->line, wrap->used);
            if (!split) split = wrap->used;
            history_push(history, wrap->line, split);
            memmove(wrap->line, wrap->line + split, wrap->used - split);
            wrap->used -= split;
        }
        wrap->line[wrap->used++] = text[i];
    }
}

static void text_wrap_end(History *history, TextWrap *wrap)
{
    history_push(history, wrap->line, wrap->used);
    wrap->used = 0;
}

/* Longest piece of one file line handed to a LineHandler at once. */
#define FILE_LINE_CAP 4096

/* How a piece handed to a LineHandler ends. */
typedef enum {
    LINE_PART,  /* the line goes on in the next piece (it is longer than FILE_LINE_CAP) */
    LINE_END,   /* the line ended with '\n' */
    LINE_EOF    /* the last line of the file had no '\n' (never empty) */
} LineEnd;

/* Called once per piece; returns false to stop reading early. */
typedef bool (*LineHandler)(void *context, const char *text, size_t length, LineEnd end);

/*
 * Open a case file for reading the way cat always has: the parent is resolved from the
 * pinned root without following symlinks, the file is opened with O_NOFOLLOW, and only a
 * regular file is accepted. On failure it prints "<operation>: ..." and returns -1.
 */
static int open_case_file(int root_fd, const char *cwd, const char *requested,
                          const char *operation, History *history)
{
    char normalized[PATH_CAP];
    const char *filename;
    int parent_fd = open_parent_for_path(root_fd, cwd, requested, normalized, &filename);
    if (parent_fd < 0) {
        print_error(history, operation, requested);
        return -1;
    }
    int fd = openat(parent_fd, filename,
                    O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    int saved_errno = errno;
    close(parent_fd);
    if (fd < 0) {
        errno = saved_errno;
        print_error(history, operation, requested);
        return -1;
    }
    struct stat st;
    if (fstat(fd, &st) < 0) {
        saved_errno = errno;
        close(fd);
        errno = saved_errno;
        print_error(history, operation, requested);
        return -1;
    }
    if (!S_ISREG(st.st_mode)) {
        close(fd);
        history_error(history, "%s: target is not a regular file", operation);
        return -1;
    }
    return fd;
}

/*
 * Read fd to the end (or until the handler returns false) and hand over its lines with
 * control characters replaced as cat shows them: '\r' dropped, a tab becomes one space,
 * other control bytes and DEL become '?'. Returns 0, or -1 with errno on a read error.
 */
static int read_text_lines(int fd, LineHandler handler, void *context)
{
    char chunk[4096];
    char line[FILE_LINE_CAP];
    size_t used = 0;
    for (;;) {
        ssize_t amount = read(fd, chunk, sizeof(chunk));
        if (amount == 0) break;
        if (amount < 0) {
            if (errno == EINTR) continue;
            /* Like cat always did: show what was read of the last line, then fail. */
            int saved_errno = errno;
            if (used) handler(context, line, used, LINE_EOF);
            errno = saved_errno;
            return -1;
        }
        for (ssize_t i = 0; i < amount; ++i) {
            unsigned char ch = (unsigned char)chunk[i];
            if (ch == '\n') {
                bool more = handler(context, line, used, LINE_END);
                used = 0;
                if (!more) return 0;
                continue;
            }
            if (ch == '\r') continue;
            if ((ch < 0x20 && ch != '\t') || ch == 0x7f) ch = '?';
            if (ch == '\t') ch = ' ';
            if (used == sizeof(line)) {
                size_t split = utf8_prefix(line, used);
                if (!split) split = used;
                bool more = handler(context, line, split, LINE_PART);
                memmove(line, line + split, used - split);
                used -= split;
                if (!more) return 0;
            }
            line[used++] = (char)ch;
        }
    }
    if (used) handler(context, line, used, LINE_EOF);
    return 0;
}

/* Close fd; a read or close error is reported as "<operation>: FILE: error". */
static void finish_case_file(int fd, int read_result, const char *operation,
                             const char *requested, History *history)
{
    int saved_errno = errno;
    bool failed = read_result < 0;
    if (close(fd) < 0 && !failed) {
        saved_errno = errno;
        failed = true;
    }
    if (failed) {
        errno = saved_errno;
        print_error(history, operation, requested);
    }
}

/* A LineHandler that shows every line, as cat does. */
typedef struct {
    History *history;
    TextWrap wrap;
} ShowLines;

static bool show_line(void *context, const char *text, size_t length, LineEnd end)
{
    ShowLines *show = context;
    text_wrap_put(show->history, &show->wrap, text, length);
    if (end != LINE_PART) text_wrap_end(show->history, &show->wrap);
    return true;
}

static void cat_file(int root_fd, const char *cwd, const char *requested, History *history)
{
    if (!requested[0]) {
        history_error(history, "%s", "usage: cat FILE");
        return;
    }
    int fd = open_case_file(root_fd, cwd, requested, "cat", history);
    if (fd < 0) return;
    ShowLines show = { .history = history };
    int result = read_text_lines(fd, show_line, &show);
    finish_case_file(fd, result, "cat", requested, history);
}

#define GREP_USAGE "grep [-i] [-n] PATTERN FILE..."

static unsigned char ascii_lower(unsigned char ch)
{
    return ch >= 'A' && ch <= 'Z' ? (unsigned char)(ch - 'A' + 'a') : ch;
}

/* Fixed-string search (no regular expressions); ignore_case folds ASCII letters only. */
static bool contains_text(const char *text, size_t length, const char *pattern,
                          size_t pattern_length, bool ignore_case)
{
    if (pattern_length > length) return false;
    for (size_t start = 0; start + pattern_length <= length; ++start) {
        size_t i = 0;
        while (i < pattern_length) {
            unsigned char a = (unsigned char)text[start + i];
            unsigned char b = (unsigned char)pattern[i];
            if (ignore_case ? ascii_lower(a) != ascii_lower(b) : a != b) break;
            ++i;
        }
        if (i == pattern_length) return true;
    }
    return false;
}

/* A LineHandler that shows the lines containing the pattern. */
typedef struct {
    History *history;
    const char *pattern;
    size_t pattern_length;
    bool ignore_case;
    bool line_numbers;
    const char *file_label;  /* shown as "FILE:" when more than one file is searched */
    unsigned long line_number;
    bool inside_line;        /* the previous piece was a LINE_PART of the same line */
} GrepLines;

static bool grep_line(void *context, const char *text, size_t length, LineEnd end)
{
    GrepLines *grep = context;
    /* A line longer than FILE_LINE_CAP is searched piece by piece under one line number. */
    if (!grep->inside_line) ++grep->line_number;
    grep->inside_line = end == LINE_PART;
    if (!contains_text(text, length, grep->pattern, grep->pattern_length, grep->ignore_case))
        return true;

    TextWrap wrap = { .used = 0 };
    if (grep->file_label) {
        text_wrap_put(grep->history, &wrap, grep->file_label, strlen(grep->file_label));
        text_wrap_put(grep->history, &wrap, ":", 1);
    }
    if (grep->line_numbers) {
        char number[32];
        int written = snprintf(number, sizeof(number), "%lu:", grep->line_number);
        if (written > 0 && (size_t)written < sizeof(number))
            text_wrap_put(grep->history, &wrap, number, (size_t)written);
    }
    text_wrap_put(grep->history, &wrap, text, length);
    text_wrap_end(grep->history, &wrap);
    return true;
}

static bool is_grep_option(const char *arg)
{
    return strcmp(arg, "-i") == 0 || strcmp(arg, "-n") == 0;
}

/* grep [-i] [-n] PATTERN FILE...: options come first; PATTERN never starts with '-'. */
static void grep_files(int root_fd, const char *cwd, const Arguments *args, History *history)
{
    bool ignore_case = false, line_numbers = false;
    size_t index = 1;
    for (; index < args->count && is_grep_option(args->values[index]); ++index) {
        if (args->values[index][1] == 'i') ignore_case = true;
        else line_numbers = true;
    }
    /* In a pipeline after the first stage there is no FILE: the input is the pipe. */
    bool from_pipe = pipe_input_fd >= 0;
    if (index >= args->count || args->values[index][0] == '-' ||
        (from_pipe ? index + 1 != args->count : index + 2 > args->count)) {
        history_error(history, "%s", from_pipe ? "usage: ... | grep [-i] [-n] PATTERN"
                                               : "usage: " GREP_USAGE);
        return;
    }
    const char *pattern = args->values[index++];
    if (from_pipe) {
        GrepLines grep = {
            .history = history,
            .pattern = pattern,
            .pattern_length = strlen(pattern),
            .ignore_case = ignore_case,
            .line_numbers = line_numbers,
        };
        if (read_text_lines(pipe_input_fd, grep_line, &grep) < 0)
            print_error(history, "grep", "(pipe)");
        return;
    }
    bool several = args->count - index > 1;
    for (; index < args->count; ++index) {
        const char *requested = args->values[index];
        int fd = open_case_file(root_fd, cwd, requested, "grep", history);
        if (fd < 0) continue;
        GrepLines grep = {
            .history = history,
            .pattern = pattern,
            .pattern_length = strlen(pattern),
            .ignore_case = ignore_case,
            .line_numbers = line_numbers,
            .file_label = several ? requested : NULL,
        };
        int result = read_text_lines(fd, grep_line, &grep);
        finish_case_file(fd, result, "grep", requested, history);
    }
}

#define FIND_USAGE "find [DIR] [-name PATTERN]"
/* Directory levels find descends below its start directory. */
#define FIND_DEPTH_LIMIT 16
/* Entries find looks at in one run, matched or not. */
#define FIND_VISIT_LIMIT (DIR_ENTRY_LIMIT * 4)

typedef struct {
    History *history;
    const char *pattern;     /* fnmatch() pattern for the name, or NULL for every entry */
    char **paths;            /* found paths from the case root, a directory ending in '/' */
    size_t count;
    size_t capacity;
    size_t visited;
    bool limited;            /* DIR_ENTRY_LIMIT results or FIND_VISIT_LIMIT entries reached */
    bool too_deep;           /* a directory below FIND_DEPTH_LIMIT was not entered */
    bool too_long;           /* an entry whose path does not fit PATH_CAP was skipped */
    bool allocation_failed;
} FindState;

static bool find_add(FindState *state, const char *path, bool is_dir)
{
    if (state->count == DIR_ENTRY_LIMIT) {
        state->limited = true;
        return false;
    }
    if (state->count == state->capacity) {
        size_t next_capacity = state->capacity ? state->capacity * 2 : 16;
        char **next = realloc(state->paths, next_capacity * sizeof(*next));
        if (!next) {
            state->allocation_failed = true;
            return false;
        }
        state->paths = next;
        state->capacity = next_capacity;
    }
    size_t length = strlen(path);
    char *copy = malloc(length + 2);
    if (!copy) {
        state->allocation_failed = true;
        return false;
    }
    memcpy(copy, path, length);
    if (is_dir) copy[length++] = '/';
    copy[length] = '\0';
    state->paths[state->count++] = copy;
    return true;
}

/*
 * Walk the directory open as dir_fd (taken over and closed here) whose path from the case
 * root is relative. Types come from fstatat(AT_SYMLINK_NOFOLLOW) and subdirectories are
 * opened with O_NOFOLLOW, so a symbolic link is listed but never followed. While Evidence
 * access is disabled, Evidence/ itself is listed but not entered (the ls rule).
 */
static void find_walk(FindState *state, int dir_fd, const char *relative, int depth)
{
    DIR *dir = fdopendir(dir_fd);
    if (!dir) {
        int saved_errno = errno;
        close(dir_fd);
        errno = saved_errno;
        print_error(state->history, "find", relative[0] ? relative : ".");
        return;
    }
    for (;;) {
        if (state->limited || state->allocation_failed) break;
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (errno) print_error(state->history, "find", relative[0] ? relative : ".");
            break;
        }
        const char *name = entry->d_name;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
        if (++state->visited > FIND_VISIT_LIMIT) {
            state->limited = true;
            break;
        }
        char path[PATH_CAP];
        int written = snprintf(path, sizeof(path), "%s%s%s", relative, relative[0] ? "/" : "",
                               name);
        if (written < 0 || (size_t)written >= sizeof(path)) {
            state->too_long = true;
            continue;
        }
        struct stat st;
        if (fstatat(dirfd(dir), name, &st, AT_SYMLINK_NOFOLLOW) < 0) {
            print_error(state->history, "find", path);
            continue;
        }
        bool is_dir = S_ISDIR(st.st_mode);
        if ((!state->pattern || fnmatch(state->pattern, name, 0) == 0) &&
            !find_add(state, path, is_dir))
            break;
        if (!is_dir) continue;
        if (!evidence_access_enabled && path_is_evidence(path)) continue;
        if (depth + 1 >= FIND_DEPTH_LIMIT) {
            state->too_deep = true;
            continue;
        }
        int child = openat(dirfd(dir), name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        if (child < 0) {
            print_error(state->history, "find", path);
            continue;
        }
        find_walk(state, child, path, depth + 1);
    }
    closedir(dir);
}

static int compare_paths(const void *left, const void *right)
{
    const char *const *a = left;
    const char *const *b = right;
    int result = strcasecmp(*a, *b);
    return result ? result : strcmp(*a, *b);
}

/* find [DIR] [-name PATTERN]: entries below DIR (default: here), sorted, from the case root. */
static void find_files(int root_fd, const char *cwd, const Arguments *args, History *history)
{
    const char *start = "", *pattern = NULL;
    bool valid = false;
    if (args->count == 1) {
        valid = true;
    } else if (args->count == 2) {
        start = args->values[1];
        valid = start[0] != '-';
    } else if (args->count == 3) {
        pattern = args->values[2];
        valid = strcmp(args->values[1], "-name") == 0;
    } else if (args->count == 4) {
        start = args->values[1];
        pattern = args->values[3];
        valid = start[0] != '-' && strcmp(args->values[2], "-name") == 0;
    }
    if (!valid) {
        history_error(history, "%s", "usage: " FIND_USAGE);
        return;
    }
    char normalized[PATH_CAP];
    if (!normalize_path(cwd, start, normalized, sizeof(normalized))) {
        print_error(history, "find", start[0] ? start : ".");
        return;
    }
    /* execute_command() checks this first; kept here so find never starts inside Evidence/. */
    if (!evidence_access_enabled && path_is_evidence(normalized)) {
        history_printf(history, "find: %s: Guardian이 접근을 차단했습니다", start);
        return;
    }
    int fd = open_directory_beneath(root_fd, normalized);
    if (fd < 0) {
        print_error(history, "find", start[0] ? start : ".");
        return;
    }
    FindState state = { .history = history, .pattern = pattern };
    find_walk(&state, fd, normalized, 0);
    if (state.count > 1) qsort(state.paths, state.count, sizeof(*state.paths), compare_paths);
    if (state.count == 0) history_add(history, "(no match)");
    for (size_t i = 0; i < state.count; ++i) {
        history_add(history, state.paths[i]);
        free(state.paths[i]);
    }
    free(state.paths);
    if (state.limited)
        history_error(history, "%s", "find: search limited to 4096 results / 16384 entries");
    if (state.too_deep) history_error(history, "%s", "find: directories deeper than 16 levels were skipped");
    if (state.too_long) history_error(history, "%s", "find: entries with too long a path were skipped");
    if (state.allocation_failed) history_error(history, "%s", "find: memory limit reached; results are partial");
}

#define HEAD_USAGE "head [-n N] FILE  (N: 1-1000)"
#define TAIL_USAGE "tail [-n N] FILE  (N: 1-1000)"
#define LINE_COUNT_DEFAULT 10
#define LINE_COUNT_MAX 1000

/* A LineHandler that shows lines first..first+count-1 (counted from 0) and then stops. */
typedef struct {
    ShowLines show;
    unsigned long first;
    unsigned long count;
    unsigned long line;  /* index of the line the next piece belongs to */
} LineRange;

static bool show_line_range(void *context, const char *text, size_t length, LineEnd end)
{
    LineRange *range = context;
    if (range->line >= range->first + range->count) return false;
    if (range->line >= range->first) show_line(&range->show, text, length, end);
    if (end != LINE_PART) ++range->line;
    return range->line < range->first + range->count;
}

/* A LineHandler that only counts lines. */
static bool count_line(void *context, const char *text, size_t length, LineEnd end)
{
    (void)text;
    (void)length;
    if (end != LINE_PART) ++*(unsigned long *)context;
    return true;
}

/* N for -n: digits only, 1..LINE_COUNT_MAX. */
static bool parse_line_count(const char *text, unsigned long *out)
{
    if (!text[0] || strlen(text) > 4) return false;
    unsigned long value = 0;
    for (const char *p = text; *p; ++p) {
        if (*p < '0' || *p > '9') return false;
        value = value * 10 + (unsigned long)(*p - '0');
    }
    if (value < 1 || value > LINE_COUNT_MAX) return false;
    *out = value;
    return true;
}

/*
 * Copy what is left on a pipe (at most PIPE_OUTPUT_CAP bytes, the most one stage can
 * write) into an anonymous memory file and return it rewound, or -1 with errno.
 */
static int copy_pipe_to_memory(int input)
{
    int copy = memfd_create("case01-pipe", MFD_CLOEXEC);
    if (copy < 0) return -1;
    char chunk[4096];
    size_t total = 0;
    while (total < PIPE_OUTPUT_CAP) {
        ssize_t amount = read(input, chunk, sizeof(chunk));
        if (amount == 0) break;
        if (amount < 0) {
            if (errno == EINTR) continue;
            goto fail;
        }
        if (!write_all(copy, chunk, (size_t)amount)) goto fail;
        total += (size_t)amount;
    }
    if (lseek(copy, 0, SEEK_SET) < 0) goto fail;
    return copy;
fail:;
    int saved_errno = errno;
    close(copy);
    errno = saved_errno;
    return -1;
}

/* head/tail [-n N] FILE: the first or last N lines (default 10), shown as cat shows them. */
static void head_tail_file(int root_fd, const char *cwd, const Arguments *args, bool tail,
                           History *history)
{
    const char *command = tail ? "tail" : "head";
    unsigned long count = LINE_COUNT_DEFAULT;
    const char *requested = NULL;
    int fd;
    if (pipe_input_fd >= 0) {
        /* In a pipeline after the first stage: no FILE, the input is the pipe. */
        if (!(args->count == 1 || (args->count == 3 && strcmp(args->values[1], "-n") == 0 &&
                                   parse_line_count(args->values[2], &count)))) {
            history_error(history, "usage: ... | %s [-n N]  (N: 1-1000)", command);
            return;
        }
        requested = "(pipe)";
        /* tail reads its input twice, which a pipe cannot do: keep a copy in memory first. */
        fd = tail ? copy_pipe_to_memory(pipe_input_fd) : dup(pipe_input_fd);
        if (fd < 0) {
            print_error(history, command, requested);
            return;
        }
    } else {
        if (args->count == 2) {
            requested = args->values[1];
        } else if (args->count == 4 && strcmp(args->values[1], "-n") == 0 &&
                   parse_line_count(args->values[2], &count)) {
            requested = args->values[3];
        }
        if (!requested || !requested[0]) {
            history_error(history, "%s", tail ? "usage: " TAIL_USAGE : "usage: " HEAD_USAGE);
            return;
        }
        fd = open_case_file(root_fd, cwd, requested, command, history);
        if (fd < 0) return;
    }
    LineRange range = { .show = { .history = history }, .first = 0, .count = count };
    int result = 0;
    if (tail) {
        /* Count the lines first, then read again from the start; nothing is buffered. */
        unsigned long total = 0;
        result = read_text_lines(fd, count_line, &total);
        if (result == 0 && lseek(fd, 0, SEEK_SET) < 0) result = -1;
        range.first = total > count ? total - count : 0;
    }
    if (result == 0) result = read_text_lines(fd, show_line_range, &range);
    finish_case_file(fd, result, command, requested, history);
}

/* wc FILE: lines ('\n' count), words (runs of non-space bytes) and bytes of the file. */
static void wc_fd(int fd, const char *label, History *history);

static void wc_file(int root_fd, const char *cwd, const char *requested, History *history)
{
    int fd = open_case_file(root_fd, cwd, requested, "wc", history);
    if (fd < 0) return;
    wc_fd(fd, requested, history);
}

/* wc FILE, or wc with no FILE after the first stage of a pipeline (the input is the pipe). */
static void wc_command(int root_fd, const char *cwd, const Arguments *args, History *history)
{
    if (pipe_input_fd < 0) {
        if (args->count != 2) history_error(history, "usage: wc FILE");
        else wc_file(root_fd, cwd, args->values[1], history);
        return;
    }
    if (args->count != 1) {
        history_error(history, "usage: ... | wc");
        return;
    }
    int fd = dup(pipe_input_fd);
    if (fd < 0) print_error(history, "wc", "(pipe)");
    else wc_fd(fd, NULL, history);
}

/* Count fd (taken over and closed); label is shown after the numbers unless it is NULL. */
static void wc_fd(int fd, const char *label, History *history)
{
    unsigned long long lines = 0, words = 0, bytes = 0;
    bool in_word = false;
    char chunk[4096];
    int result = 0;
    for (;;) {
        ssize_t amount = read(fd, chunk, sizeof(chunk));
        if (amount == 0) break;
        if (amount < 0) {
            if (errno == EINTR) continue;
            result = -1;
            break;
        }
        bytes += (unsigned long long)amount;
        for (ssize_t i = 0; i < amount; ++i) {
            char ch = chunk[i];
            if (ch == '\n') ++lines;
            bool space = ch == ' ' || ch == '\n' || ch == '\t' || ch == '\r' || ch == '\v' ||
                         ch == '\f';
            if (!space && !in_word) ++words;
            in_word = !space;
        }
    }
    if (result == 0)
        history_printf(history, "%llu %llu %llu%s%s", lines, words, bytes, label ? " " : "",
                       label ? label : "");
    finish_case_file(fd, result, "wc", label ? label : "(pipe)", history);
}

static const char *file_kind(mode_t mode)
{
    if (S_ISREG(mode)) return "regular file";
    if (S_ISDIR(mode)) return "directory";
    if (S_ISLNK(mode)) return "symbolic link (not followed)";
    if (S_ISCHR(mode)) return "character device";
    if (S_ISBLK(mode)) return "block device";
    if (S_ISFIFO(mode)) return "FIFO";
    if (S_ISSOCK(mode)) return "socket";
    return "unknown";
}

static void permission_string(mode_t mode, char out[11])
{
    out[0] = S_ISDIR(mode) ? 'd' : S_ISLNK(mode) ? 'l' : '-';
    out[1] = mode & S_IRUSR ? 'r' : '-';
    out[2] = mode & S_IWUSR ? 'w' : '-';
    out[3] = mode & S_IXUSR ? 'x' : '-';
    out[4] = mode & S_IRGRP ? 'r' : '-';
    out[5] = mode & S_IWGRP ? 'w' : '-';
    out[6] = mode & S_IXGRP ? 'x' : '-';
    out[7] = mode & S_IROTH ? 'r' : '-';
    out[8] = mode & S_IWOTH ? 'w' : '-';
    out[9] = mode & S_IXOTH ? 'x' : '-';
    out[10] = '\0';
}

/* Story times are shown in KST under any host TZ (interfaces.md 5.3). */
static void format_time_value(time_t value, char out[40])
{
    struct tm tm_value;
    time_t shifted = value + FILESYSTEM_KST_OFFSET_SECONDS;
    if (!gmtime_r(&shifted, &tm_value) ||
        !strftime(out, 40, "%Y-%m-%d %H:%M:%S KST", &tm_value))
        snprintf(out, 40, "?");
}

static void stat_file(int root_fd, const char *cwd, const char *requested, History *history)
{
    if (!requested[0]) {
        history_add(history, "usage: stat FILE");
        return;
    }
    char normalized[PATH_CAP];
    const char *filename;
    int parent_fd = open_parent_for_path(root_fd, cwd, requested, normalized, &filename);
    if (parent_fd < 0) {
        print_error(history, "stat", requested);
        return;
    }
    struct stat st;
    int result = fstatat(parent_fd, filename, &st, AT_SYMLINK_NOFOLLOW);
    int saved_errno = errno;
    close(parent_fd);
    if (result < 0) {
        errno = saved_errno;
        print_error(history, "stat", requested);
        return;
    }
    char permissions[11], modified[40];
    permission_string(st.st_mode, permissions);
    format_time_value(st.st_mtime, modified);
    history_printf(history, "File: %s", requested);
    history_printf(history, "Type: %s", file_kind(st.st_mode));
    history_printf(history, "Size: %lld bytes", (long long)st.st_size);
    history_printf(history, "Access: %s (%04o)", permissions,
                   (unsigned int)(st.st_mode & 07777));
    history_printf(history, "Owner: UID %lu / GID %lu",
                   (unsigned long)st.st_uid, (unsigned long)st.st_gid);
    history_printf(history, "Modify time: %s", modified);
}

static bool parse_arguments(const char *input, Arguments *args, const char **error)
{
    memset(args, 0, sizeof(*args));
    *error = NULL;
    char quote = '\0';
    bool escaped = false, started = false;
    size_t length = 0;
    for (const char *p = input; ; ++p) {
        char ch = *p;
        if (escaped) {
            if (!ch) {
                *error = "trailing escape";
                return false;
            }
            escaped = false;
        } else if (ch == '\\' && quote != '\'') {
            if (!started && args->count >= ARG_COUNT) {
                *error = "too many arguments";
                return false;
            }
            escaped = true;
            started = true;
            continue;
        } else if (quote) {
            if (ch == quote) {
                quote = '\0';
                continue;
            }
            if (!ch) {
                *error = "unclosed quote";
                return false;
            }
        } else if (ch == '\'' || ch == '"') {
            if (!started && args->count >= ARG_COUNT) {
                *error = "too many arguments";
                return false;
            }
            quote = ch;
            started = true;
            continue;
        } else if (!ch || ch == ' ' || ch == '\t') {
            if (started) {
                args->values[args->count][length] = '\0';
                ++args->count;
                length = 0;
                started = false;
                if (args->count == ARG_COUNT && ch && strspn(p, " \t") < strlen(p)) {
                    *error = "too many arguments";
                    return false;
                }
            }
            if (!ch) return true;
            continue;
        }

        if (!started) {
            if (args->count >= ARG_COUNT) {
                *error = "too many arguments";
                return false;
            }
            started = true;
        }
        if (length + 1 >= PATH_CAP) {
            *error = "argument is too long";
            return false;
        }
        args->values[args->count][length++] = ch;
    }
}

static void render_history_line(int y, const char *text, size_t bytes)
{
    char segment[LINE_CAP];
    size_t amount = bytes < sizeof(segment) - 1 ? bytes : sizeof(segment) - 1;
    memcpy(segment, text, amount);
    segment[amount] = '\0';
    mvaddnstr(y, 3, segment, (int)amount);
}

static size_t segment_bytes(const char *text, size_t remaining, int max_columns)
{
    mbstate_t state = {0};
    size_t offset = 0;
    int columns = 0;
    while (offset < remaining) {
        wchar_t wc;
        size_t consumed = mbrtowc(&wc, text + offset, remaining - offset, &state);
        int char_width;
        if (consumed == (size_t)-1 || consumed == (size_t)-2) {
            memset(&state, 0, sizeof(state));
            consumed = 1;
            char_width = 1;
        } else {
            if (!consumed) consumed = 1;
            char_width = wcwidth(wc);
            if (char_width < 0) char_width = 1;
        }
        if (columns + char_width > max_columns && offset) break;
        columns += char_width;
        offset += consumed;
        if (columns >= max_columns) break;
    }
    return offset ? offset : remaining;
}

static size_t wrapped_row_count(const char *text, int width)
{
    size_t length = strlen(text), count = 0, offset = 0;
    if (!length) return 1;
    while (offset < length) {
        size_t bytes = segment_bytes(text + offset, length - offset, width);
        offset += bytes;
        ++count;
    }
    return count;
}

static bool screen_too_small(void)
{
    return LINES < SHELL_MIN_LINES || COLS < SHELL_MIN_COLS;
}

/*
 * Draw text at (row, col) but never past column max_col, counting display
 * columns (a Korean character takes two). Keeps a long line from wrapping
 * onto the next row.
 */
static void draw_clipped(int row, int col, const char *text, int max_col)
{
    mbstate_t state = {0};
    size_t bytes = 0, length = strlen(text);
    int width = 0;
    while (bytes < length) {
        wchar_t wc;
        size_t consumed = mbrtowc(&wc, text + bytes, length - bytes, &state);
        if (consumed == (size_t)-1 || consumed == (size_t)-2 || consumed == 0) break;
        int w = wcwidth(wc);
        if (w < 0) w = 1;
        if (col + width + w > max_col) break;
        width += w;
        bytes += consumed;
    }
    mvaddnstr(row, col, text, (int)bytes);
}

static void render_shell(const char *cwd, const History *history)
{
    erase();
    if (screen_too_small()) {
        mvaddstr(0, 0, "Terminal too small. Resize to at least 80x20; Esc returns home.");
        refresh();
        return;
    }
    mvaddstr(0, 2, "CASE 01  |  investigator@jy-pc");
    mvhline(1, 2, '-', COLS - 4);
    if (history->dropped_oldest)
        mvaddstr(2, 3, "[older output removed: history limit reached]");
    int available = LINES - 6;
    int width = COLS - 6;
    size_t total_rows = 0;
    for (size_t i = 0; i < history->count; ++i)
        total_rows += wrapped_row_count(history->rows[(history->first + i) % HISTORY_CAP], width);
    size_t skip = total_rows > (size_t)available ? total_rows - (size_t)available : 0;
    int row = 3;
    for (size_t i = 0; i < history->count && row < LINES - 3; ++i) {
        const char *text = history->rows[(history->first + i) % HISTORY_CAP];
        size_t length = strlen(text), offset = 0;
        if (!length) {
            if (skip) --skip;
            else render_history_line(row++, "", 0);
            continue;
        }
        while (offset < length && row < LINES - 3) {
            size_t bytes = segment_bytes(text + offset, length - offset, width);
            if (skip) --skip;
            else render_history_line(row++, text + offset, bytes);
            offset += bytes;
        }
    }
    mvhline(LINES - 3, 2, '-', COLS - 4);
    if (cwd[0]) mvprintw(LINES - 2, 3, "investigator@jy-pc:~/%s$ ", cwd);
    else mvaddstr(LINES - 2, 3, "investigator@jy-pc:~$ ");
    mvaddstr(LINES - 1, 3, "help: 도움말   |   exit: 집으로 돌아가기");
    refresh();
}

static int quit_now(const ShellHooks *hooks)
{
    return hooks && hooks->quit_requested && hooks->quit_requested(hooks->context);
}

static void add_hook_message(History *history, const char *message)
{
    char copy[SHELL_HOOK_MESSAGE_MAX];
    snprintf(copy, sizeof(copy), "%s", message);
    char *save = NULL;
    for (char *line = strtok_r(copy, "\n", &save); line; line = strtok_r(NULL, "\n", &save))
        history_add(history, line);
}

static const char *evidence_title(const char *id)
{
    for (int i = 0; i < EVIDENCE_REQUIRED_COUNT; ++i)
        if (strcmp(EVIDENCE_REQUIRED[i].id, id) == 0) return EVIDENCE_REQUIRED[i].title;
    return "";
}

static int registered_count(void)
{
    int count = 0;
    for (int i = 0; i < EVIDENCE_REQUIRED_COUNT; ++i)
        if (evidence_is_registered(EVIDENCE_REQUIRED[i].id) == 1) ++count;
    return count;
}

/* Map a file to its evidence ID (9.2 step 1): E-xx, EVIDENCE_ID_NONE for a readable
   file that is not evidence, or NULL if the file is missing or not a regular file. */
static const char *resolve_evidence(int root_fd, const char *cwd, const char *requested)
{
    char normalized[PATH_CAP];
    if (!normalize_path(cwd, requested, normalized, sizeof(normalized))) return NULL;
    const char *id = EVIDENCE_ID_NONE;
    for (size_t i = 0; i < sizeof(EVIDENCE_FILES) / sizeof(EVIDENCE_FILES[0]); ++i)
        if (strcmp(normalized, EVIDENCE_FILES[i].path) == 0) id = EVIDENCE_FILES[i].id;

    char parent[PATH_CAP];
    const char *filename;
    int parent_fd = open_parent_for_path(root_fd, cwd, requested, parent, &filename);
    if (parent_fd < 0) return NULL;
    struct stat st;
    int result = fstatat(parent_fd, filename, &st, AT_SYMLINK_NOFOLLOW);
    close(parent_fd);
    if (result < 0 || !S_ISREG(st.st_mode)) return NULL;
    return id;
}

static void show_status(const char *cwd, History *history, const char *text)
{
    history_add(history, text);
    render_shell(cwd, history);
}

/* Registration flow, interfaces.md 9.2. Returns ACTION_QUIT if the game must quit. */
static ShellAction register_evidence(int root_fd, const char *cwd, const char *requested,
                                     const ShellHooks *hooks, History *history)
{
    const char *id = resolve_evidence(root_fd, cwd, requested);
    if (!id) {
        history_add(history, WRONG_EVIDENCE_MESSAGE);
        return ACTION_CONTINUE;
    }
    if (strcmp(id, EVIDENCE_ID_NONE) == 0) {
        /* 9.2 step 1a: Guardian judges the file; nothing is ever committed. */
        if (!hooks || !hooks->submit_evidence) {
            history_add(history, WRONG_EVIDENCE_MESSAGE);
            return ACTION_CONTINUE;
        }
        char message[SHELL_HOOK_MESSAGE_MAX];
        message[0] = '\0';
        show_status(cwd, history, "Guardian 확인 중...");
        int result = hooks->submit_evidence(hooks->context, EVIDENCE_ID_NONE, message,
                                            sizeof(message));
        add_hook_message(history, message);
        if (quit_now(hooks)) return ACTION_QUIT;
        if (result == SHELL_HOOK_REFUSED) {
            /* interfaces.md 6.3 / 9.2 1a: the verdict line, then exactly this line. */
            history_add(history, WRONG_EVIDENCE_MESSAGE);
            /* The company access record is not evidence, but its mtime is the key clue. */
            char normalized[PATH_CAP];
            if (normalize_path(cwd, requested, normalized, sizeof(normalized)) &&
                strcmp(normalized, ACCESS_RECORD_PATH) == 0)
                history_add(history, ACCESS_RECORD_HINT);
        }
        return ACTION_CONTINUE;
    }
    if (evidence_is_registered(id) == 1) {
        history_printf(history, "이미 등록된 증거입니다: %s %s", id, evidence_title(id));
        return ACTION_CONTINUE;
    }

    int was_complete = evidence_is_complete();
    int committed;
    if (!hooks || !hooks->submit_evidence) {
        committed = evidence_register(id);
    } else {
        char message[SHELL_HOOK_MESSAGE_MAX];
        message[0] = '\0';
        show_status(cwd, history, "Guardian 확인 중...");
        int result = hooks->submit_evidence(hooks->context, id, message, sizeof(message));
        add_hook_message(history, message);
        if (quit_now(hooks)) return ACTION_QUIT;
        if (result != SHELL_HOOK_ACCEPTED) return ACTION_CONTINUE;
        committed = evidence_register(id);
    }

    if (committed < 0) {
        history_add(history, "증거를 기록하지 못했습니다. 같은 명령을 다시 입력해 주세요.");
        return ACTION_CONTINUE;
    }
    history_printf(history, "증거 등록: %s %s (%d/%d)", id, evidence_title(id),
                   registered_count(), EVIDENCE_REQUIRED_COUNT);

    /* Automatic unlock (interfaces.md 6.4): once, when this commit completes the set. */
    if (committed == 1 && !was_complete && evidence_is_complete() &&
        hooks && hooks->request_unlock) {
        char message[SHELL_HOOK_MESSAGE_MAX];
        message[0] = '\0';
        show_status(cwd, history, "Guardian에 Evidence 해제를 요청하는 중...");
        int unlock = hooks->request_unlock(hooks->context, message, sizeof(message));
        add_hook_message(history, message);
        if (quit_now(hooks)) return ACTION_QUIT;
        /* 6.4 rule 6 / 6.6: B's own text comes after the request_unlock message. */
        if (unlock == SHELL_HOOK_ACCEPTED && evidence_access_enabled)
            history_add(history, UNLOCK_APPROVED_MESSAGE);
    }
    return ACTION_CONTINUE;
}

/* Full-screen viewer for the final note (interfaces.md 6.5). */
static ShellAction view_final_note(int root_fd, char *cwd, History *history,
                                   const ShellHooks *hooks)
{
    /* Second gate: the note needs Evidence access no matter how it was reached (6.5). */
    if (!evidence_access_enabled) {
        history_printf(history, "cat: %s: Guardian이 접근을 차단했습니다", FINAL_NOTE_PATH);
        return ACTION_CONTINUE;
    }
    char parent[PATH_CAP];
    const char *filename;
    int parent_fd = open_parent_for_path(root_fd, "", FINAL_NOTE_PATH, parent, &filename);
    int fd = parent_fd >= 0 ? openat(parent_fd, filename, O_RDONLY | O_NOFOLLOW | O_CLOEXEC) : -1;
    if (parent_fd >= 0) close(parent_fd);
    if (fd < 0) {
        print_error(history, "cat", FINAL_NOTE_PATH);
        return ACTION_CONTINUE;
    }
    char text[4096];
    size_t used = 0;
    for (;;) {
        ssize_t amount = read(fd, text + used, sizeof(text) - 1 - used);
        if (amount < 0 && errno == EINTR) continue;
        if (amount <= 0) break;
        used += (size_t)amount;
        if (used == sizeof(text) - 1) break;
    }
    close(fd);
    text[used] = '\0';

    for (;;) {
        erase();
        if (screen_too_small()) {
            /* Same limit as the Shell screen; q still closes the note. */
            mvaddstr(0, 0, "Terminal too small. Resize to at least 80x20; q closes the note.");
            refresh();
            int key = getch();
            if (quit_now(hooks)) return ACTION_QUIT;
            if (key == 'q' || key == 'Q') break;
            continue;
        }
        mvaddstr(1, 4, "account_handover_note.txt");
        mvhline(2, 4, '-', COLS - 8);
        int row = 4;
        char copy[sizeof(text)];
        memcpy(copy, text, used + 1);
        /* Split on '\n' by hand so blank lines in the note are kept (strtok_r drops them). */
        char *line = copy;
        while (line && *line != '\0' && row < LINES - 3) {
            char *next = strchr(line, '\n');
            if (next) *next++ = '\0';
            draw_clipped(row++, 6, line, COLS - 4);
            line = next;
        }
        mvhline(LINES - 3, 4, '-', COLS - 8);
        mvaddstr(LINES - 2, 4, "q: 닫기");
        refresh();
        int key = getch();
        if (quit_now(hooks)) return ACTION_QUIT;
        if (key == 'q' || key == 'Q') break;
    }

    /* Back to the Evidence screen, then hand over to the accusation step. */
    snprintf(cwd, PATH_CAP, "%s", EVIDENCE_DIR);
    history_add(history, "메모를 닫았습니다.");
    history_add(history, "아무 키나 누르면 범인 지목으로 넘어갑니다.");
    /*
     * A resize is not a key press: redraw and keep waiting. ERR still ends the wait,
     * as before, so a closed input cannot turn this into an endless loop.
     */
    for (;;) {
        render_shell(cwd, history);
        int key = getch();
        if (quit_now(hooks)) return ACTION_QUIT;
        if (key != KEY_RESIZE) break;
    }
    return ACTION_NOTE_CLOSED;
}

/* timeline: case files in mtime order, KST (6.1 rule 7). */
static void show_timeline(History *history)
{
    TimelineEntry entries[TIMELINE_CAPACITY];
    int count = timeline_build(shell_case_directory, evidence_access_enabled, entries,
                               TIMELINE_CAPACITY);
    if (count < 0) {
        print_error(history, "timeline", ".");
        return;
    }
    history_add(history, "수정 시간 순 파일 목록 (KST)");
    for (int i = 0; i < count; ++i) {
        char when[40];
        timeline_format_kst(entries[i].modified, when, sizeof(when));
        history_printf(history, "%s  %s", when, entries[i].path);
    }
    if (count == 0) history_add(history, "(empty)");
}

/* relate: relations between registered evidence (6.1 rule 7). */
static void show_relations(History *history)
{
    if (registered_count() < 2) {
        history_add(history, "증거를 두 개 이상 등록하면 관계를 볼 수 있습니다.");
        return;
    }
    history_add(history, "등록된 증거 사이의 관계");
    for (size_t i = 0; i < sizeof(EVIDENCE_RELATIONS) / sizeof(EVIDENCE_RELATIONS[0]); ++i) {
        const EvidenceRelation *relation = &EVIDENCE_RELATIONS[i];
        if (evidence_is_registered(relation->first) == 1 &&
            evidence_is_registered(relation->second) == 1)
            history_printf(history, "%s - %s: %s", relation->first, relation->second,
                           relation->text);
    }
}

static bool all_digits(const char *text)
{
    if (!text[0]) return false;
    for (const char *p = text; *p; ++p)
        if (*p < '0' || *p > '9') return false;
    return true;
}

/*
 * Mark the arguments that a command never uses as a path, so the Evidence check skips
 * them. Only these exact forms, in the positions the command itself accepts them:
 *   ls:        the option in position 1 (-a, -la, -al)
 *   grep:      the leading -i / -n options and the PATTERN after them (PATTERN never starts
 *              with '-'; grep_files() rejects that)
 *   find:      -name and its PATTERN, in position 1-2 or 2-3
 *   head/tail: -n and its number, in position 1-2
 * Everything else, including any other argument that starts with '-', is a path.
 */
static void mark_non_path_arguments(const Arguments *args, bool not_path[ARG_COUNT])
{
    memset(not_path, 0, ARG_COUNT * sizeof(*not_path));
    const char *command = args->values[0];
    if (strcmp(command, "ls") == 0) {
        if (args->count > 1 && is_ls_option(args->values[1])) not_path[1] = true;
    } else if (strcmp(command, "grep") == 0) {
        size_t i = 1;
        for (; i < args->count && is_grep_option(args->values[i]); ++i) not_path[i] = true;
        if (i < args->count && args->values[i][0] != '-') not_path[i] = true;
    } else if (strcmp(command, "find") == 0) {
        if (args->count > 2 && strcmp(args->values[1], "-name") == 0)
            not_path[1] = not_path[2] = true;
        else if (args->count > 3 && strcmp(args->values[2], "-name") == 0)
            not_path[2] = not_path[3] = true;
    } else if (strcmp(command, "head") == 0 || strcmp(command, "tail") == 0) {
        if (args->count > 2 && strcmp(args->values[1], "-n") == 0 && all_digits(args->values[2]))
            not_path[1] = not_path[2] = true;
    }
}

/*
 * Evidence access enforcement for every command that touches a path (6.2 rule 4).
 * Every argument is checked as a path, including ones starting with '-'
 * ("-/../Evidence" normalizes to "Evidence"), except the few that are never used as a
 * path (mark_non_path_arguments()). An argument that cannot be normalized is denied
 * rather than passed through. Returns false (after printing why) if the command must not run.
 */
static bool evidence_check_passes(const char *cwd, const Arguments *args, History *history)
{
    if (evidence_access_enabled) return true;
    const char *command = args->values[0];
    bool not_path[ARG_COUNT];
    mark_non_path_arguments(args, not_path);
    for (size_t i = 1; i < args->count; ++i) {
        if (not_path[i]) continue;
        char normalized[PATH_CAP];
        if (!normalize_path(cwd, args->values[i], normalized, sizeof(normalized))) {
            print_error(history, command, args->values[i]);
            return false;
        }
        if (path_is_evidence(normalized)) {
            if (strcmp(command, REGISTER_COMMAND) == 0)
                history_add(history, WRONG_EVIDENCE_MESSAGE);
            else
                history_printf(history, "%s: %s: Guardian이 접근을 차단했습니다", command,
                               args->values[i]);
            return false;
        }
    }
    return true;
}

/* Pipelines: CMD | CMD [| CMD], each stage a child process joined by pipe(). */
#define PIPE_STAGE_MAX 3
/* A pipeline still running after this long is killed. */
#define PIPE_TIMEOUT_MS 10000
#define PIPE_USAGE "usage: CMD | grep [-i] [-n] PATTERN / head [-n N] / tail [-n N] / wc " \
                   "(CMD: cat grep head tail find ls timeline, 최대 3단계)"

/*
 * Split input at each '|' that is outside quotes and not escaped, with the same quoting
 * rules as parse_arguments(). Returns the number of stages (1 if there is no '|'), or 0 if
 * a stage is empty or there are more than PIPE_STAGE_MAX.
 */
static size_t split_pipeline(const char *input, char stages[PIPE_STAGE_MAX][INPUT_CAP])
{
    size_t count = 0, start = 0;
    char quote = '\0';
    bool escaped = false;
    for (size_t i = 0;; ++i) {
        char ch = input[i];
        if (ch && escaped) {
            escaped = false;
            continue;
        }
        if (ch == '\\' && quote != '\'') {
            escaped = true;
            continue;
        }
        if (ch && quote) {
            if (ch == quote) quote = '\0';
            continue;
        }
        if (ch == '\'' || ch == '"') {
            quote = ch;
            continue;
        }
        if (ch && ch != '|') continue;
        /* No '|' at all: an ordinary command line (even an empty one), left as it is. */
        if (!ch && count == 0) return 1;
        /* End of one stage: at '|' or at the end of the input. */
        size_t length = i - start;
        if (count == PIPE_STAGE_MAX || length >= INPUT_CAP) return 0;
        memcpy(stages[count], input + start, length);
        stages[count][length] = '\0';
        if (strspn(stages[count], " \t") == length) return 0;
        ++count;
        if (!ch) return count;
        start = i + 1;
    }
}

static bool command_is(const Arguments *args, const char *name)
{
    return strcmp(args->values[0], name) == 0;
}

/*
 * The first stage may be cat, grep, head, tail, find, ls, or timeline (with their usual
 * arguments). Each later stage reads the pipe and takes no FILE: grep [-i] [-n] PATTERN,
 * head [-n N], tail [-n N], or wc.
 */
static bool pipeline_shape_ok(const Arguments *stages, size_t count)
{
    const Arguments *first = &stages[0];
    if (!(command_is(first, "cat") || command_is(first, "grep") || command_is(first, "head") ||
          command_is(first, "tail") || command_is(first, "find") || command_is(first, "ls") ||
          command_is(first, "timeline")))
        return false;
    for (size_t s = 1; s < count; ++s) {
        const Arguments *args = &stages[s];
        if (command_is(args, "grep")) {
            size_t i = 1;
            while (i < args->count && is_grep_option(args->values[i])) ++i;
            if (i + 1 != args->count || args->values[i][0] == '-') return false;
        } else if (command_is(args, "head") || command_is(args, "tail")) {
            unsigned long n;
            if (!(args->count == 1 || (args->count == 3 && strcmp(args->values[1], "-n") == 0 &&
                                       parse_line_count(args->values[2], &n))))
                return false;
        } else if (command_is(args, "wc")) {
            if (args->count != 1) return false;
        } else {
            return false;
        }
    }
    return true;
}

/* One stage, in its child process: the usual command code, writing to history->pipe. */
static void run_pipeline_stage(int root_fd, const char *cwd, const Arguments *args,
                               History *history)
{
    if (command_is(args, "cat")) {
        if (args->count != 2) history_error(history, "usage: cat FILE");
        else cat_file(root_fd, cwd, args->values[1], history);
    } else if (command_is(args, "grep")) {
        grep_files(root_fd, cwd, args, history);
    } else if (command_is(args, "head") || command_is(args, "tail")) {
        head_tail_file(root_fd, cwd, args, command_is(args, "tail"), history);
    } else if (command_is(args, "find")) {
        find_files(root_fd, cwd, args, history);
    } else if (command_is(args, "ls")) {
        ls_command(root_fd, cwd, args, history);
    } else if (command_is(args, "timeline")) {
        if (args->count != 1) history_error(history, "usage: timeline");
        else show_timeline(history);
    } else if (command_is(args, "wc")) {
        wc_command(root_fd, cwd, args, history);
    }
}

/* Child side of a stage. Never returns; touches no ncurses state and ends with _exit(). */
static void pipeline_child(int root_fd, const char *cwd, const Arguments *args, int input,
                           int output, int errors)
{
    /* A later stage (head) may end first: get EPIPE from write() instead of dying. */
    struct sigaction ignore = { .sa_handler = SIG_IGN };
    sigemptyset(&ignore.sa_mask);
    sigaction(SIGPIPE, &ignore, NULL);
    /* Ctrl+C and the other quit signals end the stage instead of the game's flag handler. */
    struct sigaction standard = { .sa_handler = SIG_DFL };
    sigemptyset(&standard.sa_mask);
    sigaction(SIGINT, &standard, NULL);
    sigaction(SIGTERM, &standard, NULL);
    sigaction(SIGHUP, &standard, NULL);

    static History child_history;  /* only .pipe is used: rows go to the pipes */
    static PipeOutput pipe_output;
    pipe_output = (PipeOutput){ .out_fd = output, .err_fd = errors };
    child_history.pipe = &pipe_output;
    pipe_input_fd = input;
    run_pipeline_stage(root_fd, cwd, args, &child_history);
    _exit(0);
}

/* Bytes read back from one pipe, at most cap; the rest is read and dropped. */
typedef struct {
    char *data;
    size_t length;
    size_t cap;
    bool open;
} PipeText;

/* Read what is ready on text's fd; returns false at EOF or on an error. */
static bool pipe_text_read(int fd, PipeText *text)
{
    char chunk[4096];
    ssize_t amount = read(fd, chunk, sizeof(chunk));
    if (amount < 0) return errno == EINTR || errno == EAGAIN;
    if (amount == 0) return false;
    size_t room = text->cap - text->length;
    size_t keep = (size_t)amount < room ? (size_t)amount : room;
    if (keep) {
        char *next = realloc(text->data, text->length + keep);
        if (!next) return true;  /* keep reading so the stages can finish; drop the bytes */
        text->data = next;
        memcpy(text->data + text->length, chunk, keep);
        text->length += keep;
    }
    return true;
}

static void push_pipe_text(History *history, const PipeText *text)
{
    size_t start = 0;
    for (size_t i = 0; i < text->length; ++i) {
        if (text->data[i] != '\n') continue;
        history_push(history, text->data + start, i - start);
        start = i + 1;
    }
    if (start < text->length) history_push(history, text->data + start, text->length - start);
}

static long elapsed_ms(const struct timespec *since)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (long)(now.tv_sec - since->tv_sec) * 1000 + (now.tv_nsec - since->tv_nsec) / 1000000;
}

/*
 * Run the stages, each in a child made by fork() and joined to the next by pipe(). Only the
 * last stage's output comes back to this process, which pushes it to the history after the
 * error lines of all stages. Every unused pipe end is closed right away, every child is
 * reaped with waitpid(), and a pipeline still running after PIPE_TIMEOUT_MS is killed.
 */
static void run_pipeline(int root_fd, const char *cwd, const Arguments *stages, size_t count,
                         History *history, const ShellHooks *hooks)
{
    int error_pipe[2];
    if (pipe2(error_pipe, O_CLOEXEC) < 0) {
        print_error(history, "pipe", "|");
        return;
    }
    pid_t children[PIPE_STAGE_MAX];
    size_t started = 0;
    int previous = -1;  /* read end of the last started stage's output */
    bool start_failed = false;
    for (size_t s = 0; s < count; ++s) {
        int output[2];
        if (pipe2(output, O_CLOEXEC) < 0) {
            start_failed = true;
            break;
        }
        pid_t child = fork();
        if (child < 0) {
            int saved_errno = errno;
            close(output[0]);
            close(output[1]);
            errno = saved_errno;
            start_failed = true;
            break;
        }
        if (child == 0) {
            close(output[0]);
            close(error_pipe[0]);
            pipeline_child(root_fd, cwd, &stages[s], previous, output[1], error_pipe[1]);
        }
        children[started++] = child;
        close(output[1]);
        if (previous >= 0) close(previous);
        previous = output[0];
    }
    int start_errno = errno;
    close(error_pipe[1]);

    bool timed_out = false;
    PipeText out = { .cap = PIPE_OUTPUT_CAP, .open = !start_failed && previous >= 0 };
    PipeText err = { .cap = PIPE_ERROR_CAP * PIPE_STAGE_MAX, .open = true };
    if (start_failed) {
        /* Stop the stages already running: they see EPIPE or are killed. */
        if (previous >= 0) close(previous);
        previous = -1;
        for (size_t i = 0; i < started; ++i) kill(children[i], SIGKILL);
    }
    struct timespec begin;
    clock_gettime(CLOCK_MONOTONIC, &begin);
    while (out.open || err.open) {
        long left = PIPE_TIMEOUT_MS - elapsed_ms(&begin);
        if (!timed_out && (left <= 0 || quit_now(hooks))) {
            timed_out = true;
            for (size_t i = 0; i < started; ++i) kill(children[i], SIGKILL);
        }
        /* After a kill every write end closes at once; give the EOFs a short moment. */
        if (timed_out && left < -1000) break;
        struct pollfd fds[2];
        nfds_t used = 0;
        int out_index = -1, err_index = -1;
        if (out.open) {
            fds[used] = (struct pollfd){ .fd = previous, .events = POLLIN };
            out_index = (int)used++;
        }
        if (err.open) {
            fds[used] = (struct pollfd){ .fd = error_pipe[0], .events = POLLIN };
            err_index = (int)used++;
        }
        int ready = poll(fds, used, timed_out ? 100 : (left > 200 ? 200 : (int)left + 1));
        if (ready < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (out_index >= 0 && fds[out_index].revents)
            out.open = pipe_text_read(previous, &out);
        if (err_index >= 0 && fds[err_index].revents)
            err.open = pipe_text_read(error_pipe[0], &err);
    }
    if (previous >= 0) close(previous);
    close(error_pipe[0]);
    for (size_t i = 0; i < started; ++i) {
        /* Normally already exited (both pipes reached EOF); otherwise it was just killed. */
        if (!timed_out && (out.open || err.open)) kill(children[i], SIGKILL);
        while (waitpid(children[i], NULL, 0) < 0 && errno == EINTR) {
        }
    }

    push_pipe_text(history, &err);
    push_pipe_text(history, &out);
    free(err.data);
    free(out.data);
    if (start_failed) {
        errno = start_errno;
        print_error(history, "pipe", "|");
    }
    if (timed_out) history_add(history, "pipe: 시간이 초과되어 명령을 중단했습니다.");
}

/* A command line with '|': check every stage, then run them. */
static void execute_pipeline(int root_fd, const char *cwd, char stages[PIPE_STAGE_MAX][INPUT_CAP],
                             size_t count, History *history, const ShellHooks *hooks)
{
    static Arguments stage_args[PIPE_STAGE_MAX];
    for (size_t s = 0; s < count; ++s) {
        const char *parse_error;
        if (!parse_arguments(stages[s], &stage_args[s], &parse_error)) {
            history_printf(history, "parse: %s", parse_error);
            return;
        }
        if (!stage_args[s].count) {
            history_add(history, PIPE_USAGE);
            return;
        }
    }
    /* One stage pointing into Evidence/ stops the whole line (6.2 rule 4). */
    for (size_t s = 0; s < count; ++s)
        if (!evidence_check_passes(cwd, &stage_args[s], history)) return;
    if (!pipeline_shape_ok(stage_args, count)) {
        history_add(history, PIPE_USAGE);
        return;
    }
    run_pipeline(root_fd, cwd, stage_args, count, history, hooks);
}

static ShellAction execute_command(int root_fd, char *cwd, const char *input, History *history,
                                   const ShellHooks *hooks)
{
    char prompt[INPUT_CAP + PATH_CAP + 8];
    if (cwd[0]) snprintf(prompt, sizeof(prompt), "~/%s$ %s", cwd, input);
    else snprintf(prompt, sizeof(prompt), "~$ %s", input);
    history_add(history, prompt);

    /* A '|' outside quotes makes a pipeline. */
    static char stages[PIPE_STAGE_MAX][INPUT_CAP];
    size_t stage_count = split_pipeline(input, stages);
    if (stage_count != 1) {
        if (stage_count == 0) history_add(history, PIPE_USAGE);
        else execute_pipeline(root_fd, cwd, stages, stage_count, history, hooks);
        return ACTION_CONTINUE;
    }

    Arguments args;
    const char *parse_error;
    if (!parse_arguments(input, &args, &parse_error)) {
        history_printf(history, "parse: %s", parse_error);
        return ACTION_CONTINUE;
    }
    if (!args.count) return ACTION_CONTINUE;
    const char *command = args.values[0];

    if (!evidence_check_passes(cwd, &args, history)) return ACTION_CONTINUE;

    if (strcmp(command, "help") == 0) {
        if (!require_count(&args, 1, 1, "help", history)) return ACTION_CONTINUE;
        /* Korean descriptions, especially for the game's own commands (team decision, 2026-11-27). */
        static const char *const HELP_LINES[] = {
            "[기본 명령]",
            "ls [-a] [DIR]    파일 목록 (-a: 숨김 파일 포함)",
            "cd [DIR]         폴더 이동",
            "pwd              현재 위치",
            "cat FILE         파일 내용 보기",
            "stat FILE        파일 정보 (수정 시각 등)",
            "",
            "[수사 도구]",
            "timeline         파일을 수정 시각순으로 보기",
            "grep [-i] [-n] 문자열 FILE...  문자열 찾기 (-i 대소문자 무시, -n 줄 번호)",
            "find [DIR] [-name 패턴]        이름으로 파일 찾기 (예: -name '*.log')",
            "head/tail [-n N] FILE  파일 앞/뒤 N줄 보기 (기본 10줄)",
            "wc FILE          줄 수, 단어 수, 바이트 수 세기",
            "CMD | grep/head/tail/wc  파이프: 앞 명령의 출력을 이어 받기 (최대 3단계)",
            REGISTER_COMMAND " FILE    파일을 증거로 등록 (Guardian 인증)",
            "relate           등록한 증거 사이의 연결 고리 보기 (증거 2개 이상)",
            "",
            "clear  help  exit",
            "경로에 공백이 있으면 '작은따옴표'나 \"큰따옴표\"로 감싸세요.",
        };
        for (size_t i = 0; i < sizeof(HELP_LINES) / sizeof(HELP_LINES[0]); ++i) {
            /* history_add() skips empty text, so a blank separator line is pushed directly. */
            if (HELP_LINES[i][0] == '\0') history_push(history, "", 0);
            else history_add(history, HELP_LINES[i]);
        }
    } else if (strcmp(command, "pwd") == 0) {
        if (!require_count(&args, 1, 1, "pwd", history)) return ACTION_CONTINUE;
        history_printf(history, "/%s", cwd);
    } else if (strcmp(command, "ls") == 0) {
        ls_command(root_fd, cwd, &args, history);
    } else if (strcmp(command, "cd") == 0) {
        if (!require_count(&args, 1, 2, "cd [DIR]", history)) return ACTION_CONTINUE;
        change_directory(root_fd, cwd, args.count == 2 ? args.values[1] : "", history);
    } else if (strcmp(command, "cat") == 0) {
        if (!require_count(&args, 2, 2, "cat FILE", history)) return ACTION_CONTINUE;
        char normalized[PATH_CAP];
        if (normalize_path(cwd, args.values[1], normalized, sizeof(normalized)) &&
            strcmp(normalized, FINAL_NOTE_PATH) == 0)
            return view_final_note(root_fd, cwd, history, hooks);
        cat_file(root_fd, cwd, args.values[1], history);
    } else if (strcmp(command, "grep") == 0) {
        grep_files(root_fd, cwd, &args, history);
    } else if (strcmp(command, "find") == 0) {
        find_files(root_fd, cwd, &args, history);
    } else if (strcmp(command, "head") == 0 || strcmp(command, "tail") == 0) {
        head_tail_file(root_fd, cwd, &args, command[0] == 't', history);
    } else if (strcmp(command, "wc") == 0) {
        wc_command(root_fd, cwd, &args, history);
    } else if (strcmp(command, "stat") == 0) {
        if (!require_count(&args, 2, 2, "stat FILE", history)) return ACTION_CONTINUE;
        stat_file(root_fd, cwd, args.values[1], history);
    } else if (strcmp(command, "timeline") == 0) {
        if (!require_count(&args, 1, 1, "timeline", history)) return ACTION_CONTINUE;
        show_timeline(history);
    } else if (strcmp(command, "relate") == 0) {
        if (!require_count(&args, 1, 1, "relate", history)) return ACTION_CONTINUE;
        show_relations(history);
    } else if (strcmp(command, REGISTER_COMMAND) == 0) {
        if (!require_count(&args, 2, 2, REGISTER_COMMAND " FILE", history)) return ACTION_CONTINUE;
        return register_evidence(root_fd, cwd, args.values[1], hooks, history);
    } else if (strcmp(command, "clear") == 0) {
        if (!require_count(&args, 1, 1, "clear", history)) return ACTION_CONTINUE;
        history->first = 0;
        history->count = 0;
        history->dropped_oldest = false;
    } else if (strcmp(command, "exit") == 0) {
        if (!require_count(&args, 1, 1, "exit", history)) return ACTION_CONTINUE;
        return ACTION_EXIT;
    } else {
        history_printf(history, "%s: command not found (try help)", command);
    }
    return ACTION_CONTINUE;
}

int shell_run(const char *case_directory, const ShellHooks *hooks)
{
    int root_fd = open_case_root(case_directory);
    if (root_fd < 0) return SHELL_EXIT_ERROR;
    shell_case_directory = case_directory;
    int shell_root = dup(root_fd);
    close(root_fd);
    if (shell_root < 0) return SHELL_EXIT_ERROR;

    History history = {0};
    char cwd[PATH_CAP] = "";
    /*
     * Start-up guide. 18 rows, so it fits the 80x24 history area (LINES - 6) without
     * scrolling. history_add() skips empty text, so blank lines are pushed directly.
     */
    for (size_t i = 0; i < sizeof(SHELL_INTRO_LINES) / sizeof(SHELL_INTRO_LINES[0]); ++i) {
        if (SHELL_INTRO_LINES[i][0] == '\0') history_push(&history, "", 0);
        else history_add(&history, SHELL_INTRO_LINES[i]);
    }

    char input[INPUT_CAP];
    int exit_code = SHELL_EXIT_NORMAL;
    int input_errors = 0;  /* consecutive ERR from getnstr(), not counting KEY_RESIZE */
    for (;;) {
        /* Access was revoked while inside Evidence/: move to the case root (6.2 rule 5). */
        if (!evidence_access_enabled && path_is_evidence(cwd)) {
            cwd[0] = '\0';
            history_add(&history, "Evidence 접근 권한이 없어 홈 폴더로 이동했습니다.");
        }
        render_shell(cwd, &history);
        if (screen_too_small()) {
            int key = getch();
            if (quit_now(hooks)) {
                exit_code = SHELL_EXIT_QUIT;
                break;
            }
            if (key == 27) break;
            continue;
        }
        size_t prompt_col = cwd[0]
            ? 3 + strlen("investigator@jy-pc:~/") + strlen(cwd) + 2
            : 3 + strlen("investigator@jy-pc:~$ ");
        move(LINES - 2, (int)prompt_col);
        input[0] = '\0';
        echo();
        curs_set(1);
        int result = getnstr(input, (int)sizeof(input) - 1);
        noecho();
        curs_set(0);
        if (quit_now(hooks)) {
            exit_code = SHELL_EXIT_QUIT;
            break;
        }
        /*
         * A resize ends getnstr() with KEY_RESIZE, not Enter. Do not run what was typed
         * so far (or echo an empty prompt line); redraw and read the line again.
         * If something had been typed, say that it was dropped.
         */
        if (result == KEY_RESIZE) {
            input_errors = 0;
            if (input[0] != '\0') history_add(&history, RESIZE_CANCEL_MESSAGE);
            continue;
        }
        /*
         * A signal can interrupt one read, but a closed terminal or pty makes every read
         * fail at once. Stop instead of spinning on ERR forever.
         */
        if (result == ERR) {
            if (++input_errors >= INPUT_ERROR_LIMIT) {
                exit_code = SHELL_EXIT_ERROR;
                break;
            }
            continue;
        }
        input_errors = 0;
        ShellAction action = execute_command(shell_root, cwd, input, &history, hooks);
        if (action == ACTION_EXIT) break;
        if (action == ACTION_NOTE_CLOSED) {
            exit_code = SHELL_EXIT_NOTE_CLOSED;
            break;
        }
        if (action == ACTION_QUIT) {
            exit_code = SHELL_EXIT_QUIT;
            break;
        }
    }
    close(shell_root);
    return exit_code;
}

int shell_set_evidence_access(int enabled)
{
    if (enabled != 0 && enabled != 1) return -1;
    evidence_access_enabled = enabled;
    return 0;
}
