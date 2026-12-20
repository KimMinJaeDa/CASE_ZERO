# CASE ZERO — Module Interface Specification

**Project:** CASE ZERO
**Course:** ELEC462 System Programming
**Team:** 13
**Version:** 3.0 r4 — official development baseline (adopted 2026-11-19, T1), with the T2 amendment (0.5) and the A0 revision (2026-11-23)
**Environment:** Ubuntu 24.04 / WSL2
**Language:** C

> This document is the contract between the A, B, and C modules: public headers, function behavior, IPC protocol, ownership, and error handling.
>
> - Story and gameplay rules come from `docs/story.md`. If this document contradicts story.md, this document is wrong and must be corrected.
> - Work items, order, and test plans are in `docs/development.md`.
> - **Section 2 is the only place where headers, structures, enums, and constants are defined.** Every later section describes behavior and refers back to section 2.
> - Items marked open in section 15 are not decided and need a decision before they are implemented.

---

## 0. Change History

| Version | Date | Summary |
|---|---|---|
| 2.0 | 2026-11 | First agreed specification |
| 3.0 r1 | 2026-11-19 | Alignment with `docs/story.md` |
| 3.0 r2 | 2026-11-19 | Audit fixes (see 0.2), followed by a consistency pass (see 0.3) |
| 3.0 r3 | 2026-11-19 | User decisions recorded (see 0.4): automatic unlock; A's INVESTIGATION state, evidence list entry, runtime log exposure, timeout and queue size |
| 3.0 r3 (T1) | 2026-11-19 | Adopted by the user as the official development baseline for A, B, and C. No separate team approval step. |
| 3.0 r3 (T2) | 2026-11-19 | Amendment: A keeps A-22–A-26 (game-side monitor thread). See 0.5. |
| 3.0 r3 (final thread structure) | 2026-11-19 | User confirmed the two-thread structure (A Game Monitor Thread + C Guardian Monitor Thread) and A-23 = `guardian_poll_event()` loop. Added single-receiver rules (7.7), non-blocking game-side sends (7.5), condvar broadcast and request-slot states (10.7), and an overflow rule for non-fatal errors (10.5). No header, prototype, or IPC change. |
| 3.0 r4 (A0) | 2026-11-23 | Team decisions of 2026-11-23: non-evidence files are submitted as `EVIDENCE_ID_NONE` and judged "증거로 인정되지 않음" by Guardian (2.1, 3.6, 6.3, 7.3, 9.2, 10.6, 11.2); `timeline` and `relate` commands (6.1); section 15 items 1–5 and 7 closed. One header line added (2.1); no prototype or IPC message change. |

### 0.1 Changes from v2.0 to v3.0

Development had not started, so the v2.0 APIs were revised directly.

| # | Change | Reason |
|---|---|---|
| 1 | *(Superseded in part by T2, 0.5.)* The Monitor Thread exists only in the Guardian Process and is owned by C. The Game Process creates no threads. | The 2026-11-02 meeting moved the monitor thread from C to A (meeting-note section "A-4 멀티스레드 감시 (C에서 이동)", items A-22 to A-26). v2.0 then placed the Monitor Thread inside the Guardian Process. v3.0 keeps the v2.0 placement: inotify, the thread, and the IPC handler all live in the Guardian Process, and a single-threaded Game Process makes the fork-before-threads rule trivial. |
| 2 | `ps`, `kill`, and `accuse` are not Shell commands. | Killing Guardian would open Evidence without E-01 to E-03, which bypasses story.md §6.3. A real `kill` can terminate the Guardian Process or host processes. `accuse` was replaced by the suspect selection screen (story.md §8.2, §12). |
| 3 | Evidence registration happens inside the Shell through `ShellHooks`. | story.md §10.5: the player tries to register files while investigating. v2.0 gave the blocking `shell_run()` no path to Guardian. |
| 4 | `shell_run()` takes `hooks` and returns `SHELL_EXIT_NOTE_CLOSED`. | story.md §8.2: switch to suspect selection only after the note is read and closed. |
| 5 | Evidence access is not reset by `shell_run()`. | The v2.0 rule "shell_run() starts with access disabled" re-locked Evidence after approval. |
| 6 | Guardian log query (`guardian_request_log()`, `MSG_LOG_*`). | Meeting-note C-32 had no interface. |
| 7 | B's `evidence_policy.h` is the required-evidence list, and C includes it. | Meeting-note and story B-38: B defines the unlock condition and gives it to C. |
| 8 | E-01 is B's story data. The runtime Guardian log is never evidence. | v2.0 did not distinguish B-36 from C-18. |
| 9 | `GuardianEvent.evidence_id`, plus named file-change and error enums. | Match replies to requests and classify errors. |
| 10 | `filesystem_prepare_case()` and KST display rules. | Git does not keep mtimes. story.md §10.4 needs mtime 21:50 KST. |
| 11 | Guardian child signal, `SIGPIPE`, EOF, and stop-timeout rules. | Ctrl+C and dead-child handling were undefined. |
| 12 | `ipc.h` is private to C. | Only C's code is on both ends of the socket. |

### 0.2 Revision 2 Audit Fixes

| Problem found in r1 | Fix in r2 |
|---|---|
| Each function prototype was written twice (header block and its own subsection) | Prototypes appear only in section 2 |
| `guardian.h` block said "see section 2" instead of being complete | Every header in section 2 is complete as written |
| Enums were referred to as `GuardianFileChange` / `GuardianErrorCode` but were anonymous | Enums are tagged with those names |
| `EVIDENCE_ID_MAX` and the 16-byte ID fields were separate magic numbers | All ID buffers use `EVIDENCE_ID_MAX` from `evidence_policy.h` |
| IPC message table order did not follow enum values | Table lists explicit numeric values |
| B committed evidence locally **before** Guardian confirmed it. A lost reply left B "registered" and Guardian "not registered", with no retry path. | Guardian-first commit (section 9) |
| Automatic unlock was written as the rule in the body and as undecided in Open Items | r2 listed both triggers as alternatives. Superseded in r3: automatic unlock is decided (0.4, 6.4). |
| Any `GUARDIAN_EVENT_ERROR`, including a log-write failure, revoked access | Fatal and non-fatal errors are separated (section 11) |
| A's handling of non-matching events while waiting, the queue, overflow, and timeouts were undefined | Section 10 |
| Ctrl+C inside the Shell had no way to reach the Shell | `quit_requested` hook and `SHELL_EXIT_QUIT` |
| KST handling was only described in general terms | Concrete method in section 5 |
| Monitor Thread function IDs C-35 to C-39 were presented as decided, although no source defines them | Numbering became an open item. Resolved by T2 (0.5): A-22–A-26 stay A's, and no new IDs are created. |

### 0.3 Consistency Pass (r2, final audit)

| Problem | Fix |
|---|---|
| 2.7 said one hook call carries two Guardian messages (r1 behavior). In r2, automatic unlock is a separate `request_unlock` call. | 2.7 corrected; the message contract is defined in 6.6 |
| The hook message contract (initialization, termination, empty, failure) was undefined | New 6.6 |
| 11.4 gave `quit_requested` the `enum ShellHookResult` return type | 11.4 separates it (zero or nonzero) |
| The Shell checked `quit_requested()` only after input, so a quit during a hook was noticed only after the next keypress | 6.1 rule 3: also after every hook call |
| 3.1: the child initialized inotify before it received the watch path in `MSG_START` | 3.1 steps reordered |
| 3.1: "127 bytes or longer" rejected a path that fits | Corrected to "longer than 127 bytes" |
| 9.2 said "retry allowed" after `SHELL_HOOK_FAILED`, which contradicts 10.4 | 9.2 wording aligned with 9.3 and 10.4 |
| 10.5 polled Guardian only in `HOME`, but 11.2 expects detection during `ACCUSATION`/`ENDING` | 10.5: poll in every non-Shell state |
| 6.4 did not say how the two unlock alternatives differ in implementation | Rows were added in r2. Superseded in r3: 6.4 now specifies only the automatic trigger. |

### 0.4 User Decisions Recorded in r3 (2026-11-19)

| Decision | Effect in this document |
|---|---|
| Evidence unlock is automatic. The explicit unlock command alternative is discarded. | 6.1 rule 5, 6.4, 9.2 step 5, 10.6, 13, 14.2. No header, function, or ID changes. |
| A-09 `INVESTIGATION` is the investigation-notebook (evidence list) screen state. It is not the house investigation-message state. | 1.4, 10.5 |
| The A-13 evidence list is opened from `HOME` with a shortcut key, not by a Shell command. The key itself is undecided. | 1.4, 15 |
| The C-32 runtime log query stays. It is not a player-facing feature, and is reachable only through a development and demonstration path. The access method is chosen at implementation. | 3.4, 4.7, 15 |
| `GAME_GUARDIAN_REPLY_TIMEOUT_MS` = 3000 and `GAME_EVENT_QUEUE_CAP` = 32 (A-internal constants) | 10.3, 10.5, 15 |

### 0.5 T2 Amendment — Game-Side Monitor Thread Stays with A (2026-11-19)

The user decided that A keeps A-22–A-26 as in the meeting notes. The monitor-thread functions are **not** transferred to C.

| Area | Before T2 (r1–r3) | After T2 |
|---|---|---|
| A-22–A-26 | Retired from A; their functions moved to C | **A's.** They implement the **Game Monitor Thread** in the Game Process (10.7). |
| Game Process threads | Single thread | Main thread plus the Game Monitor Thread, created after `guardian_start()` (12.1) |
| C-13–C-19 inotify, Guardian Monitor Thread, internal pipe | C, inside the Guardian Process | Unchanged: C, inside the Guardian Process (section 8) |
| Who calls `guardian_poll_event()` | The main thread, while waiting inside hooks | Only the Game Monitor Thread. Hooks hand their request to it and wait for the result (10.3). |
| Public headers, function names, prototypes, IPC | — | Unchanged |
| C's contract | — | Unchanged. While the Game Monitor Thread runs, all `guardian_*` calls come from that one thread, so C's functions need no thread safety. |

A-23 ("C의 파일시스템 감시 함수 호출"): C's filesystem monitoring runs in the Guardian Process, and its results reach the game only through `guardian_poll_event()`. A-23 is therefore the `guardian_poll_event()`-based Guardian IPC monitor loop. Confirmed by the user on 2026-11-19 (final thread structure).

---

## 1. Principles, Ownership, Visibility

### 1.1 General Rules

1. Each module exposes only the headers listed in 1.2.
2. Modules use other modules only through those headers. No module includes another module's `.c` file.
3. Public names, types, parameters, and return values change only by agreement and an update to this document.
4. Each structure, enum, and constant is defined exactly once (section 2).
5. Every public function defines its caller, success, failure, and side effects.

### 1.2 Ownership and Header Visibility

| Module | Owner | Directory | Header | Visible to |
|---|---|---|---|---|
| Game | A — 김민재 | `src/game/` | `game.h` | A only |
| Shell | B — 김도연 | `src/shell/` | `shell.h` | A, B |
| Filesystem | B | `src/filesystem/` | `filesystem.h` | A, B |
| Evidence | B | `src/evidence/` | `evidence.h` | A, B |
| Evidence policy | B | `src/evidence/` | `evidence_policy.h` | A, B, C |
| Timeline | B | `src/timeline/` | none public | B only |
| Guardian | C — 이은호 | `src/guardian/` | `guardian.h` | A, C |
| Guardian IPC | C | `src/guardian/` | `ipc.h` | C only |

### 1.3 Call Direction

```text
A ──▶ B   filesystem_prepare_case, evidence_init, evidence_is_registered,
          evidence_is_complete, evidence_cleanup, shell_run, shell_set_evidence_access
A ──▶ C   guardian_start, guardian_submit_evidence, guardian_request_unlock,
          guardian_request_log, guardian_poll_event, guardian_stop
B ──▶ B   Shell → evidence_is_registered, evidence_register, evidence_is_complete
B ──▶ A   ShellHooks callbacks (function pointers supplied by A)
C ──▶ B   evidence_policy.h constants only (no function calls)
```

- B never calls Guardian functions.
- C never calls Shell, Evidence, or Filesystem functions.
- A never includes `ipc.h` and never calls `evidence_register()`.
- Inside A, `guardian_start()` and `guardian_stop()` run on the main thread. Every other `guardian_*` call is made only by the Game Monitor Thread (10.7).

### 1.4 Responsibilities

**A — Game:**
- House exploration, investigation messages, game state machine, suspect selection, endings, retry (story.md §8, §9).
- The investigation-notebook screen (A-13), shown in the `INVESTIGATION` state. It is opened from `HOME` with the `Tab` key, closed with `Tab`, and uses `evidence_is_registered()` and the `EVIDENCE_REQUIRED` titles. There is no Shell command for it.
- A development and demonstration path to the runtime Guardian log (`guardian_request_log()`, C-32). It is not a player-facing feature, and its access method is chosen at implementation.
- The `ShellHooks` implementation.
- Guardian lifecycle, events, and the event queue (section 10).
- The **Game Monitor Thread** (A-22 create, A-23 monitor loop, A-24 mutex, A-25 stop request, A-26 join; 10.7). It receives Guardian's monitoring results and replies. It never touches curses, the Shell, or Evidence.
- Owns the **game authorization state** and is the **only caller** of `shell_set_evidence_access()`.
- Process signal handlers, ncurses, root Makefile, integration.

**B — Shell, Filesystem, Evidence, Timeline:**
- Shell commands and sandbox.
- Case data and `filesystem_prepare_case()`.
- File-to-ID resolution and the local evidence registry.
- `evidence_policy.h`.
- Enforcing Evidence access in every file command.
- The registration command, and the automatic unlock trigger after the third commit (9.2 step 5). There is no unlock command.
- Final note viewer.
- KST display.
- Timeline.

**C — Guardian:**
- Guardian Process (`fork`, `waitpid`, stop timeout), IPC (`socketpair`, `SOCK_SEQPACKET`).
- Child signal policy.
- Policy execution and the authoritative Guardian evidence store.
- Guardian-side filesystem monitoring inside the Guardian Process: inotify (C-13–C-19), the Guardian Monitor Thread, and the internal pipe (section 8).
- Runtime log and log query.

---

## 2. Public Headers (authoritative definitions)

### 2.1 `src/evidence/evidence_policy.h` (B)

```c
#ifndef EVIDENCE_POLICY_H
#define EVIDENCE_POLICY_H

/* Size of every evidence ID buffer, including the terminating NUL. */
#define EVIDENCE_ID_MAX 16

#define EVIDENCE_REQUIRED_COUNT 3

/* Submitted for a file that is not E-01..E-03 (9.2). Never stored. */
#define EVIDENCE_ID_NONE "NONE"

typedef struct {
    const char *id;     /* e.g. "E-01" */
    const char *title;  /* display title from story.md §6.2 */
} EvidencePolicyEntry;

static const EvidencePolicyEntry EVIDENCE_REQUIRED[EVIDENCE_REQUIRED_COUNT] = {
    { "E-01", "Guardian 접근 및 삭제 시도 로그" },
    { "E-02", "감사 보고서 수정 기록" },
    { "E-03", "현관 스마트 도어락 로그" },
};

#endif
```

### 2.2 `src/evidence/evidence.h` (B)

```c
#ifndef EVIDENCE_H
#define EVIDENCE_H

#include "evidence_policy.h"

int evidence_init(void);
int evidence_register(const char *evidence_id);
int evidence_is_registered(const char *evidence_id);
int evidence_is_complete(void);
void evidence_cleanup(void);

#endif
```

### 2.3 `src/filesystem/filesystem.h` (B)

```c
#ifndef FILESYSTEM_H
#define FILESYSTEM_H

/* Story times are Korean Standard Time (UTC+9, no daylight saving). */
#define FILESYSTEM_KST_OFFSET_SECONDS (9 * 60 * 60)

int filesystem_prepare_case(const char *case_directory);

#endif
```

### 2.4 `src/shell/shell.h` (B)

```c
#ifndef CASE01_SHELL_H
#define CASE01_SHELL_H

#include <stddef.h>

/* shell_run() return values */
enum ShellExit {
    SHELL_EXIT_ERROR       = -1,  /* case root unusable or unrecoverable Shell error */
    SHELL_EXIT_NORMAL      = 0,   /* player typed exit */
    SHELL_EXIT_NOTE_CLOSED = 1,   /* final note opened and closed */
    SHELL_EXIT_QUIT        = 2    /* hooks->quit_requested() returned nonzero */
};

/* ShellHooks callback return values */
enum ShellHookResult {
    SHELL_HOOK_FAILED   = -1,  /* Guardian unavailable or communication failure */
    SHELL_HOOK_ACCEPTED = 0,   /* evidence accepted / unlock approved */
    SHELL_HOOK_REFUSED  = 1    /* evidence rejected / unlock denied */
};

/* Size of the message buffer the Shell passes to hooks. */
#define SHELL_HOOK_MESSAGE_MAX 256

typedef struct {
    void *context;

    /* Forward one evidence ID to Guardian and wait for its result. */
    int (*submit_evidence)(void *context, const char *evidence_id,
                           char *message, size_t message_size);

    /* Ask Guardian to authorize Evidence access and wait for its result. */
    int (*request_unlock)(void *context, char *message, size_t message_size);

    /* Return nonzero if the game must quit (for example after SIGINT). */
    int (*quit_requested)(void *context);
} ShellHooks;

int shell_run(const char *case_directory, const ShellHooks *hooks);
int shell_set_evidence_access(int enabled);

#endif
```

### 2.5 `src/guardian/guardian.h` (C)

```c
#ifndef GUARDIAN_H
#define GUARDIAN_H

#include "evidence_policy.h"   /* EVIDENCE_ID_MAX */

#define GUARDIAN_MESSAGE_MAX   128
#define GUARDIAN_LOG_QUERY_MAX 64

typedef struct {
    int type;                               /* enum GuardianEventType */
    int value;                              /* see section 3.6 */
    char evidence_id[EVIDENCE_ID_MAX];      /* REGISTER_RESULT only, else "" */
    char message[GUARDIAN_MESSAGE_MAX];     /* NUL-terminated text */
} GuardianEvent;

enum GuardianEventType {
    GUARDIAN_EVENT_FILE_CHANGED = 1,
    GUARDIAN_EVENT_REGISTER_RESULT,
    GUARDIAN_EVENT_UNLOCK_RESULT,
    GUARDIAN_EVENT_ERROR,
    GUARDIAN_EVENT_LOG_ENTRY,
    GUARDIAN_EVENT_LOG_END
};

enum GuardianFileChange {
    GUARDIAN_FILE_CREATED = 1,
    GUARDIAN_FILE_MODIFIED,
    GUARDIAN_FILE_DELETED
};

enum GuardianErrorCode {
    GUARDIAN_ERR_IPC = 1,          /* Guardian-side send/receive failure      (fatal)     */
    GUARDIAN_ERR_INVALID_MESSAGE,  /* malformed, truncated, or unknown message (fatal)    */
    GUARDIAN_ERR_MONITOR,          /* Monitor Thread or inotify failure        (non-fatal) */
    GUARDIAN_ERR_LOG               /* runtime log write failure                (non-fatal) */
};

int guardian_start(const char *watch_path);
int guardian_submit_evidence(const char *evidence_id);
int guardian_request_unlock(void);
int guardian_request_log(void);
int guardian_poll_event(int timeout_ms, GuardianEvent *event);
void guardian_stop(void);

#endif
```

### 2.6 `src/guardian/ipc.h` (C, private)

```c
#ifndef IPC_H
#define IPC_H

#include "evidence_policy.h"   /* EVIDENCE_ID_MAX */

#define IPC_DATA_MAX 128

typedef struct {
    int type;                           /* enum GuardianMessageType */
    int value;
    char evidence_id[EVIDENCE_ID_MAX];
    char data[IPC_DATA_MAX];
} GuardianMessage;

enum GuardianMessageType {
    MSG_START             = 1,
    MSG_START_RESULT      = 2,
    MSG_REGISTER_EVIDENCE = 3,
    MSG_REGISTER_RESULT   = 4,
    MSG_UNLOCK_REQUEST    = 5,
    MSG_SHUTDOWN          = 6,
    MSG_FILE_CHANGED      = 7,
    MSG_UNLOCK_RESULT     = 8,
    MSG_ERROR             = 9,
    MSG_LOG_REQUEST       = 10,
    MSG_LOG_ENTRY         = 11,
    MSG_LOG_END           = 12
};

#endif
```

Values 1 to 9 are exactly the v2.0 values. The `ipc.h` currently in the repository predates v2.0 and uses different numbers. It must be replaced, not merged.

### 2.7 Constant Relationships

- `GuardianEvent.message` (128) and `GuardianMessage.data` (128) hold at most 127 bytes of text.
- `SHELL_HOOK_MESSAGE_MAX` (256) is the size of the buffer the Shell passes to each hook call. One call writes one message: A's wording, which may quote one Guardian `message` of up to 127 bytes. See 6.6.

---

## 3. Guardian API (C; caller A)

### 3.1 guardian_start(watch_path)

Starts the Guardian Process. A calls it once, during `game_init()`.

Steps:
1. `socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv)`.
2. `fork()`. Each side closes the unused end.
3. The child applies the signal policy (3.8) and waits for `MSG_START`.
4. The parent sends `MSG_START` (`data` = `watch_path`).
5. On `MSG_START`, the child opens the runtime log, inotify on `watch_path`, the internal pipe, and the Guardian Monitor Thread. It then replies with `MSG_START_RESULT` (`value` = 1 on success, 0 on failure).
6. The parent waits synchronously for `MSG_START_RESULT`, with a C-defined timeout.

Returns:
- `0`: Guardian is ready.
- `-1`: Bad argument (NULL, empty, or longer than 127 bytes), `socketpair`/`fork` failure, child initialization failure, communication failure, or timeout. Before returning `-1`, the function releases everything it created, including killing and reaping a started child.

Rules:
- `MSG_START_RESULT` is consumed here and never surfaces through `guardian_poll_event()`.
- No thread may exist in the Game Process when it is called.
- The game uses `watch_path = "data/case01/Evidence"`.

### 3.2 guardian_submit_evidence(evidence_id)

Sends `MSG_REGISTER_EVIDENCE`.

Returns:
- `0`: Sent.
- `-1`: Bad argument (NULL, empty, or `EVIDENCE_ID_MAX` bytes or longer), Guardian not running, or send failure.

The result arrives as `GUARDIAN_EVENT_REGISTER_RESULT` carrying the same `evidence_id`.

### 3.3 guardian_request_unlock()

Sends `MSG_UNLOCK_REQUEST`. Returns `0` if sent and `-1` if Guardian is not running or the send fails. The result arrives as `GUARDIAN_EVENT_UNLOCK_RESULT`.

### 3.4 guardian_request_log()

Sends `MSG_LOG_REQUEST`. Returns `0` if sent and `-1` if Guardian is not running or the send fails.

Caller: the Game Monitor Thread, on behalf of A's development and demonstration path to the runtime log (1.4). It is never part of player-facing gameplay, and a log request is never outstanding while a hook waits (10.2).

The reply is up to `GUARDIAN_LOG_QUERY_MAX` `GUARDIAN_EVENT_LOG_ENTRY` events (most recent entries, oldest first), followed by one `GUARDIAN_EVENT_LOG_END`.

### 3.5 guardian_poll_event(timeout_ms, event)

Receives one event. In the game, only the Game Monitor Thread calls it (10.7).

| `timeout_ms` | Behavior |
|---|---|
| `0` | Do not wait |
| `> 0` | Wait up to that many milliseconds |
| `-1` | Wait without limit |

Returns:
- `1`: An event was written to `*event`.
- `0`: No event within the timeout, or the wait was interrupted by a signal (`EINTR`) before a message arrived. The caller checks its quit flag and decides whether to poll again.
- `-1`: `event` is NULL, Guardian is not running, the peer closed (Guardian Process exited), or a socket error occurred. After the first `-1` caused by peer close or a socket error, every later call returns `-1` until `guardian_stop()`.

Rules:
- At most one IPC message is consumed per call. Others stay queued in the socket.
- Each message is validated (7.5). A malformed message is converted into `GUARDIAN_EVENT_ERROR` with `GUARDIAN_ERR_INVALID_MESSAGE`. It is not dropped silently.

### 3.6 Event Field Values

| `type` | `value` | `evidence_id` | `message` |
|---|---|---|---|
| `GUARDIAN_EVENT_FILE_CHANGED` | `enum GuardianFileChange` | "" | Path relative to the watch path |
| `GUARDIAN_EVENT_REGISTER_RESULT` | 1 accepted (new or already stored), 0 rejected (any ID not in `EVIDENCE_REQUIRED`, including `EVIDENCE_ID_NONE`) | Submitted ID | Description. For `value = 0` exactly `증거로 인정되지 않음` (7.3) |
| `GUARDIAN_EVENT_UNLOCK_RESULT` | 1 approved, 0 denied | "" | Description |
| `GUARDIAN_EVENT_ERROR` | `enum GuardianErrorCode` | "" | Description |
| `GUARDIAN_EVENT_LOG_ENTRY` | 0 | "" | One log line (7.6) |
| `GUARDIAN_EVENT_LOG_END` | Number of entries sent | "" | "" |

### 3.7 guardian_stop()

1. Send `MSG_SHUTDOWN`. A failure here is ignored, because the child may already be dead.
2. The child stops and joins the Guardian Monitor Thread, closes inotify, the pipe, the log, and its socket, then exits.
3. The parent calls `waitpid()` for up to `GUARDIAN_STOP_TIMEOUT_MS` (C-internal, 2000 ms). If the child is still alive, the parent sends `SIGKILL` and calls `waitpid()` again.
4. The parent closes its socket.

The function is safe when Guardian was never started, failed, died, or was already stopped. Repeated calls do nothing.

### 3.8 Guardian Child Process Rules

1. Immediately after `fork()`, the child sets `SIGINT`, `SIGQUIT`, `SIGHUP`, and `SIGTSTP` to `SIG_IGN`. Terminal signals reach the whole process group, and only the Game Process decides shutdown.
2. Both processes send with `MSG_NOSIGNAL`. A closed peer is an error return, never `SIGPIPE`.
3. The child exits on `MSG_SHUTDOWN` **or** when `recv` returns 0 (peer closed). If the game dies, the child does not linger.
4. The child never uses the terminal or ncurses.
5. The child keeps the **authoritative Guardian evidence store**: the set of accepted IDs, without duplicates. It is never reset during a session.

---

## 4. Evidence API (B)

### 4.1 evidence_init()

- Caller: A, once at startup.
- Creates an empty registry.
- Returns `0` on success and `-1` on failure.

### 4.2 evidence_register(evidence_id)

- Caller: **the Shell only (B)**.
- Records `evidence_id` in the local registry.
- When hooks are present, the Shell calls it only after Guardian accepted the ID (section 9).
- Returns:
  - `1`: newly recorded.
  - `0`: already recorded.
  - `-1`: ID not in `EVIDENCE_REQUIRED`, bad argument, or internal failure.
- Reading a file never calls it.

### 4.3 evidence_is_registered(evidence_id)

- Callers: A and the Shell.
- Returns `1` if recorded, `0` if not recorded, and `-1` for a bad argument.

### 4.4 evidence_is_complete()

- Callers: A and the Shell.
- Returns `1` if every `EVIDENCE_REQUIRED` ID is recorded, otherwise `0`.

### 4.5 evidence_cleanup()

- Caller: A, once at shutdown.
- The registry is never reset during a session. Leaving the Shell, choosing a wrong suspect, and retrying all keep it (story.md §8.2).

### 4.6 File-to-ID Resolution (B internal)

Which case file corresponds to E-01, E-02, or E-03 is B's data and B's validation logic (B-21). It has no public API.

### 4.7 E-01 Versus the Runtime Guardian Log

| | E-01 | Runtime Guardian log |
|---|---|---|
| Owner | B (B-36) | C (C-18, C-31) |
| Content | Guardian access and deletion attempts recorded on 2026-11-13 (for example the 21:48 failures) | Events detected by the real Guardian Process while the game runs |
| Location | A case file under `data/case01/` (B chooses the path) | `logs/guardian.log`, relative to the game's working directory (outside `data/case01/`; ignored by `logs/` and `*.log` in `.gitignore`) |
| Visible in the Shell | Yes | No |
| Registrable | Yes, as E-01 | Never |
| Player access | `cat` / `stat` | None. A's development and demonstration path only (`guardian_request_log()`) |

The runtime log is never written inside the watch path. Its entries never reference `E-xx` as evidence.

---

## 5. Filesystem API and Time Rules (B)

### 5.1 filesystem_prepare_case(case_directory)

- Caller: A, once, **before `guardian_start()`**. Guardian is not watching yet, so setup is never reported as tampering.
- Sets access and modification times of B's case files with `utimensat()`, according to story.md §4 and §10.4.
- Never creates, deletes, or rewrites file contents.
- Returns `0` on success and `-1` on failure (with `errno` set).

### 5.2 Storing Times

- Every story time is KST wall-clock time.
- B stores the corresponding absolute instant (seconds since the Unix epoch, which is UTC-based).
- Conversion: `epoch = utc_seconds(Y, M, D, h, m, s) - FILESYSTEM_KST_OFFSET_SECONDS`.
  - `utc_seconds` is computed arithmetically (a days-from-civil formula) or the values are written as constants.
  - Do not use `mktime()`, which depends on the host time zone.
- Example: 2026-11-13 21:50:00 KST = `1794574200` (check with `date -d '2026-11-13 21:50:00 +0900' +%s`).

### 5.3 Displaying Times in the Shell

- Every time the Shell prints (for example in `stat`) is formatted as `t + FILESYSTEM_KST_OFFSET_SECONDS`, converted with `gmtime_r()`, then `strftime("%Y-%m-%d %H:%M:%S")`, followed by a KST marker.
- The Shell must not call `setenv("TZ", …)`, `tzset()`, or `localtime*()` for story times. The result is the same under any host `TZ`, including WSL's default UTC.

### 5.4 Limits

- `ctime` cannot be set from user space. It shows when `filesystem_prepare_case()` ran.
- Reading a file can update its `atime` (`relatime`).
- The Shell's `stat` shows only `mtime` (section 15 item 4). `atime` and `ctime` are not shown.

---

## 6. Shell API (B; caller A)

### 6.1 shell_run(case_directory, hooks)

Runs the Shell until the player exits, closes the final note, or the game must quit.

- `case_directory`: `data/case01`.
- `hooks`:
  - May be NULL. B's standalone tests use NULL.
  - A NULL member skips that feature: a NULL `submit_evidence` means a local-only commit, a NULL `request_unlock` means no unlock, and a NULL `quit_requested` means the Shell never checks for quit.
  - The game passes all three members.

| Return | Meaning | A's next state |
|---|---|---|
| `SHELL_EXIT_NORMAL` | `exit` | `HOME` |
| `SHELL_EXIT_NOTE_CLOSED` | Final note opened and closed (6.5) | `ACCUSATION` |
| `SHELL_EXIT_QUIT` | `quit_requested()` returned nonzero | Shutdown |
| `SHELL_EXIT_ERROR` | Case root unusable or unrecoverable error | `HOME`, with an error message |

Rules:
1. The Shell owns the screen for the whole call. A draws nothing during `shell_run()`, including inside hooks.
2. The Shell needs blocking input. A sets `timeout(-1)` before the call and restores its own timeout after it.
3. The Shell calls `quit_requested()` after every input attempt **and after every hook call returns**. Input interrupted by a signal returns `ERR`, which counts as an attempt. If `quit_requested()` returns nonzero, the Shell returns `SHELL_EXIT_QUIT` immediately, without waiting for more input.
4. `shell_run()` never changes the Evidence access state.
5. Player commands are `ls [-a]`, `cd`, `pwd`, `cat`, `stat`, `grep`, `find`, `head`, `tail`, `wc`, `timeline`, `relate`, `help`, `clear`, `exit`, and the registration command `register` (6.3). There is no unlock command: unlock is automatic (6.4). `ps`, `kill`, and `accuse` do not exist.
6. Before calling `submit_evidence` or `request_unlock`, the Shell should show a short status line (for example "Guardian 확인 중...") and `refresh()`, because the hook can block for up to A's reply timeout (10.3).
7. `timeline` and `relate` take no arguments.
   - `timeline` lists case files in time order, using only each file's `mtime`, shown in KST (5.3). A file is not listed if any component of its path begins with `.`, so files inside hidden directories are excluded too.
   - `relate` shows the relations between registered evidence (IDs with `evidence_is_registered() == 1`). With fewer than two registered, it prints one notice line (wording is B's choice).
   - Both follow the Evidence access rules of 6.2: while access is disabled they never list, read, or reveal anything under `Evidence/`. They use no hook and no other module's API (Timeline is B-internal, 1.2).
8. Search commands (added 2026-12-20). All are implemented in C inside the Shell; no external program is run (`exec`, `system`, `popen`). Files are opened like `cat`: the parent is resolved from the case root without following symlinks, the file is opened with `O_NOFOLLOW`, and only a regular file is read. A wrong option or argument count prints one `usage: ...` line.
   - `grep [-i] [-n] PATTERN FILE...`: fixed-string search (not a regular expression). `-i` ignores ASCII case, `-n` adds line numbers, and with two or more files each line starts with `FILE:`. Options come before PATTERN, and PATTERN cannot start with `-`.
   - `find [DIR] [-name PATTERN]`: entries below DIR (default: the current directory), matched with `fnmatch()` when `-name` is given, sorted, and shown as paths from the case root (a directory ends in `/`). Symbolic links are listed but never followed. At most 16 directory levels, 4096 results, and 16384 visited entries.
   - `head [-n N] FILE`, `tail [-n N] FILE`: the first or last N lines (default 10, N from 1 to 1000).
   - `wc FILE`: line count, word count, and byte count.
9. Pipelines (added 2026-12-20): `CMD | CMD [| CMD]`, at most three stages, no redirection. A `|` inside quotes or after `\` is not a separator. The first stage is `cat`, `grep`, `head`, `tail`, `find`, `ls`, or `timeline` with its usual arguments; each later stage reads the previous stage's output and takes no FILE: `grep [-i] [-n] PATTERN`, `head [-n N]`, `tail [-n N]`, or `wc`. Any other shape prints one `usage: ...` line and runs nothing.
   - Each stage runs in a child process made with `fork()` and joined to the next with `pipe()`. A child does not touch ncurses, runs the Shell's own C command code (no `exec`, `system`, or `popen`), writes its rows to the pipe, and ends with `_exit()`. Error and usage lines go to a separate error pipe, so they are shown and not passed on to the next stage.
   - The Shell closes every pipe end it does not use, reads only the last stage's output and the error pipe, and reaps every child with `waitpid()`. It then shows the error lines and after them the output.
   - Limits: one stage writes at most 256 KiB (a notice line is shown when this cuts the output). A pipeline still running after 10 seconds, or when quit is requested, is killed with `SIGKILL` and reaped. A stage ignores `SIGPIPE`, so a later stage that ends early (`head`) only makes the earlier stage's writes fail with `EPIPE`.

### 6.2 shell_set_evidence_access(enabled)

- Caller: **A only**.
- Returns `0` on success and `-1` if `enabled` is not 0 or 1.

Rules:
1. The state is disabled at process start.
2. It persists across `shell_run()` calls, returns to the house, accusation, and retry.
3. A may call it from inside a hook. The new state applies from the next command.
4. While disabled, every command that touches files or directories (`ls`, `cd`, `cat`, `stat`, `grep`, `find`, `head`, `tail`, `wc`, registration) denies `Evidence/` and everything under it. Every argument is normalized and checked as a path, even one that starts with `-`, except the arguments that are never used as a path: the `ls` option, `grep`'s leading `-i`/`-n` and its PATTERN, `find`'s `-name` and its PATTERN, and the `-n` of `head`/`tail` with its number. So `grep Evidence FILE` and `find . -name Evidence` are allowed, but a path such as `-/../Evidence` is denied. An argument that cannot be normalized is denied. `find` lists the `Evidence` folder itself but does not descend into it (the same as `ls`). In a pipeline the same check runs on every stage before anything starts; if any stage is denied, no stage runs.
5. When the state becomes disabled and the Shell's current directory is inside `Evidence/`, the Shell moves the current directory to the case root and prints a notice on its next screen update.
6. The state is game-internal and never changes Linux permissions.

### 6.3 Registration Command

- Syntax: `register FILE` (one file argument).
- Any file may be named (story.md §10.5).
- Flow: see section 9.2.
- A file that is not E-01..E-03 is submitted to Guardian as `EVIDENCE_ID_NONE`. Guardian judges it "증거로 인정되지 않음", and the Shell prints that result as one history line (the hook message, 6.6). It then prints exactly `다른 증거를 등록해 주세요.` as a history line. After it, the Shell continues normally: no penalty and no state change.

### 6.4 Automatic Unlock (decided 2026-11-19)

Unlock is requested automatically. The player has no unlock command.

1. **Trigger.** The Shell calls `hooks->request_unlock()` exactly once: right after the local commit (`evidence_register()` returns 1) that makes `evidence_is_complete()` change from 0 to 1 (9.2 step 5).
   - That commit happens only after Guardian accepted the third ID (9.2 step 4).
   - The trigger therefore always follows Guardian's acceptance of all three IDs.
2. **Access.** Evidence access is enabled only inside `request_unlock`, after a valid `UNLOCK_RESULT(value = 1)` (10.6, 11.1). Until then every command denies `Evidence/`.
3. **No duplicate requests.**
   - The registry is never reset (4.5), so the 0 → 1 transition happens at most once per session.
   - Repeated registrations stop at 9.2 step 2 before any hook call.
   - `request_unlock` itself returns ACCEPTED without IPC if already authorized (10.6).
4. **Local commit failure.** If Guardian accepted the third ID but `evidence_register()` returned `-1`, the store is not complete yet and no unlock request is sent. When the player repeats the command, Guardian answers `1` again (idempotent), the commit succeeds, and the trigger fires then (9.3).
5. **Failure.** If `request_unlock` returns `SHELL_HOOK_FAILED`, Guardian is `UNAVAILABLE` for the session (10.4), access stays disabled, and there is no later trigger. `SHELL_HOOK_REFUSED` with complete evidence is treated as fatal by A (10.6), so it also ends in `FAILED`.
6. **Messages.** Unlock uses its own hook call and buffer (6.6), separate from the third `submit_evidence` call. The Shell prints, in order:
   - the `submit_evidence` message,
   - B's registration text,
   - the `request_unlock` message.

The hook interface (2.4) and function IDs are unchanged by this decision.

### 6.5 Final Note Viewer

- The file is `Evidence/account_handover_note.txt` (story.md §6.4). B owns the path constant.
- Opening the file with `cat` (or a B viewer command) shows a viewer the player must close explicitly. The close key is `q`, and the viewer shows `q: 닫기` at the bottom.
- Opening alone never returns from `shell_run()`.
- Closing redraws the Shell screen with the current directory in `Evidence/` (the "Evidence 화면" in story.md §8.2), and then `shell_run()` returns `SHELL_EXIT_NOTE_CLOSED`. Whether the Shell waits for a key between the redraw and the return is an open item.
- Opening the note requires Evidence access, so this return implies Guardian approval.

### 6.6 Hook Message Contract

Applies to `submit_evidence` and `request_unlock`. `quit_requested` has no message.

| Rule | B (Shell, caller) | A (hook, callee) |
|---|---|---|
| Buffer | Passes a buffer of `SHELL_HOOK_MESSAGE_MAX` bytes with `message[0] = '\0'` | Writes at most `message_size - 1` bytes plus a NUL terminator, truncating at a UTF-8 character boundary |
| When written | — | On every return value, including `SHELL_HOOK_FAILED` |
| Content | — | Player-facing text describing the Guardian result. May be empty. Lines are separated by `'\n'`. |
| Display | Prints the message in the Shell screen right after the hook returns, then prints its own text (for example B's registration line) | Never draws; never calls curses |
| Ownership | The buffer belongs to the Shell. A must not keep the pointer after returning. | — |

---

## 7. IPC Protocol (C)

### 7.1 Channel

`socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv)`: bidirectional, message boundaries preserved.

### 7.2 Messages

| Value | Message | Direction | `value` | `evidence_id` | `data` |
|---|---|---|---|---|---|
| 1 | `MSG_START` | Game → Guardian | 0 | — | watch path |
| 2 | `MSG_START_RESULT` | Guardian → Game | 1 ok / 0 fail | — | description |
| 3 | `MSG_REGISTER_EVIDENCE` | Game → Guardian | 0 | ID | — |
| 4 | `MSG_REGISTER_RESULT` | Guardian → Game | 1 accepted / 0 rejected | echoed ID | description |
| 5 | `MSG_UNLOCK_REQUEST` | Game → Guardian | 0 | — | — |
| 6 | `MSG_SHUTDOWN` | Game → Guardian | 0 | — | — |
| 7 | `MSG_FILE_CHANGED` | Guardian → Game | `GuardianFileChange` | — | relative path |
| 8 | `MSG_UNLOCK_RESULT` | Guardian → Game | 1 approved / 0 denied | — | description |
| 9 | `MSG_ERROR` | Guardian → Game | `GuardianErrorCode` | — | description |
| 10 | `MSG_LOG_REQUEST` | Game → Guardian | 0 | — | — |
| 11 | `MSG_LOG_ENTRY` | Guardian → Game | 0 | — | log line |
| 12 | `MSG_LOG_END` | Guardian → Game | entry count | — | — |

"—" means all bytes are zero.

### 7.3 Guardian Processing Rules

- `MSG_REGISTER_EVIDENCE`:
  - The ID is in `EVIDENCE_REQUIRED` → add it to the store if absent, reply `value = 1`. A resubmitted stored ID is also `1` and is not counted again.
  - The ID is not in `EVIDENCE_REQUIRED` (including `EVIDENCE_ID_NONE`) → reply `value = 0` at once, with `data` = `증거로 인정되지 않음`. The ID is never added to the store.
- `MSG_UNLOCK_REQUEST`: reply `1` if the store contains every `EVIDENCE_REQUIRED` ID, otherwise `0`. Each request is answered independently. The decision is recorded in the runtime log, and failures are counted (C-27).
- `MSG_LOG_REQUEST`: send the entries, then `MSG_LOG_END`.
- Requests are handled in arrival order, and replies are sent in that order. `MSG_FILE_CHANGED` and `MSG_ERROR` may appear between replies.

### 7.4 Message Flows

```text
Init:      Game ─START(path)─▶ Guardian ─START_RESULT─▶ Game        (inside guardian_start)
Register:  Game ─REGISTER_EVIDENCE(id)─▶ Guardian ─REGISTER_RESULT(value,id)─▶ Game
Unlock:    Game ─UNLOCK_REQUEST─▶ Guardian ─UNLOCK_RESULT(value)─▶ Game
Log:       Game ─LOG_REQUEST─▶ Guardian ─LOG_ENTRY×n (n ≤ 64)─▶ ─LOG_END(n)─▶ Game
Async:     Guardian Monitor Thread ─pipe─▶ IPC handler ─FILE_CHANGED─▶ Game (received by the Game Monitor Thread)
Shutdown:  Game ─SHUTDOWN─▶ Guardian exits                          (inside guardian_stop)
```

### 7.5 Validation Rules (both directions)

1. Send and receive exactly `sizeof(GuardianMessage)` bytes.
2. Receive with `recvmsg()` (or equivalent). Reject packets that have `MSG_TRUNC` set or whose size is not `sizeof(GuardianMessage)`.
3. Every string field must contain a NUL within its array. Unused fields must be zero.
4. A type that is unknown, or not valid in that direction, is rejected.
5. Send with `MSG_NOSIGNAL`. Game-side sends (`guardian_submit_evidence`, `guardian_request_unlock`, `guardian_request_log`) must also never block indefinitely. Use `MSG_DONTWAIT` (or a non-blocking socket). A full socket buffer (`EAGAIN`) returns `-1`.
   - Reason: a send stuck on a hung Guardian would keep the Game Monitor Thread from exiting, and `pthread_join()` (A-26) would deadlock at shutdown.
   - With at most one outstanding request (10.2), a full buffer means Guardian has stopped reading, and A treats it as fatal.
6. A successful send never means the request succeeded.

### 7.6 Runtime Log

- Written only by the Guardian Process.
- Each entry has time, event type, and target (C-31). Event types include start, stop, file created/modified/deleted, evidence accepted/rejected, unlock approved/denied, and error.
- The file is `logs/guardian.log` (4.7). If `logs/` does not exist, Guardian creates it.
- Each entry is one text line `[시각] 종류 내용` (time, event type, target or description).
  - `시각` is the actual current time in KST, formatted `YYYY-MM-DD HH:MM:SS`. It is computed as in 5.3 (`t + FILESYSTEM_KST_OFFSET_SECONDS`, then `gmtime_r()`), without changing `TZ`. The same line, at most 127 bytes, is sent in `data` of `MSG_LOG_ENTRY`. A displays lines verbatim.

### 7.7 Socket Receivers (one reader per socket end)

| Socket end | Only receiver | Exception |
|---|---|---|
| Game Process end | The Game Monitor Thread (A-23), from its creation (A-22) to its join (A-26) | `guardian_start()` consumes `MSG_START_RESULT` on the main thread before the Game Monitor Thread exists. After the join, `guardian_stop()` (main thread) may drain or close the socket. Neither overlaps the thread's lifetime. |
| Guardian Process end | The Guardian IPC handler | None. The Guardian Monitor Thread never reads or writes the socket (section 8). |

No socket end is ever read by two threads at the same time.

---

## 8. Guardian Monitor (C, Guardian Process only)

- Target: `data/case01/Evidence/`
- APIs used: `inotify_init1`, `inotify_add_watch`, `poll`, `read`, `pipe`, `pthread_create`, `pthread_join`

Rules:
1. The Guardian Process creates the **Guardian Monitor Thread** after `fork()`. The Game Process never creates or controls it. It is a different thread from A's Game Monitor Thread (10.7), which runs in the Game Process and only receives Guardian's results through `guardian_poll_event()`.
2. The Guardian Monitor Thread writes event records only to the internal pipe. It never touches the IPC socket or Game Process state.
3. The IPC handler `poll()`s the socket and the pipe, converts pipe records into `MSG_FILE_CHANGED`, and writes the runtime log. It is the only thread in the Guardian Process that reads or writes the IPC socket (7.7).
4. Detect created, modified, and deleted files. C chooses the exact masks. `IN_ATTRIB` and `IN_ACCESS` are not required, so reading files or later `atime` updates produce no events.
5. Stop sequence: set the stop request (an atomic flag plus a wake-up fd), `pthread_join()`, then close the pipe and inotify.
6. Data shared between the Guardian Monitor Thread and the IPC handler outside the pipe (the stop flag) is atomic or protected by `pthread_mutex`.
7. If monitoring fails after start, Guardian sends `MSG_ERROR(GUARDIAN_ERR_MONITOR)` and keeps serving IPC.

Resource ownership:

| Resource | Created and released by |
|---|---|
| `socketpair` fds, Guardian Process, `waitpid` | C |
| Guardian Monitor Thread, inotify, internal pipe, runtime log, Guardian evidence store | C (child) |
| ncurses, game signal handlers, game authorization state, A event queue | A |
| Game Monitor Thread and its mutex and condition variable (A-22–A-26) | A (Game Process) |
| Local evidence registry (`evidence_init`/`cleanup`, called by A) | B |
| Shell access state (static, default disabled) | B |

---

## 9. Evidence State Model and Registration

### 9.1 Two Stores, One Success Criterion

| Store | Owner | Process | Role |
|---|---|---|---|
| Guardian evidence store | C | Guardian | **Authoritative.** Decides unlock. |
| Local evidence registry | B | Game | Confirmed copy. Used for "already registered" checks, `evidence_is_complete()`, and A's evidence list |

**Invariant:** when hooks are present, an ID is in the local registry **only if** Guardian has accepted it. Both stores use the same success criterion: a `REGISTER_RESULT` with `value = 1` for that ID.

`EVIDENCE_ID_NONE` is never in either store.

The reverse can happen: Guardian has an ID that B does not, if B's commit failed after acceptance. It is harmless because resubmission is idempotent (7.3) and the next attempt brings both stores together.

### 9.2 Registration Flow (Shell, B)

```text
Player: register FILE
 1. Resolve FILE → evidence ID.
      unreadable/denied (missing, not a regular file, or under Evidence/ while access is disabled)
                → print "다른 증거를 등록해 주세요." → done (no hook call)
      a readable file that is not E-01..E-03 → id = EVIDENCE_ID_NONE → step 1a
 1a. id == EVIDENCE_ID_NONE:
      hooks == NULL or submit_evidence == NULL → print "다른 증거를 등록해 주세요." → done
      r = hooks->submit_evidence(ctx, EVIDENCE_ID_NONE, msg, sizeof msg); print msg
                (REFUSED: one line with Guardian's judgment "증거로 인정되지 않음")
      r == SHELL_HOOK_REFUSED → print "다른 증거를 등록해 주세요." → done
      r == SHELL_HOOK_FAILED  → done (as in step 4)
      Nothing is committed in any case: evidence_register() is never called with EVIDENCE_ID_NONE.
 2. evidence_is_registered(id) == 1 → print "이미 등록된 증거입니다" (B wording) → done
 3. hooks == NULL or submit_evidence == NULL → evidence_register(id) → print result → step 5
 4. r = hooks->submit_evidence(ctx, id, msg, sizeof msg); print msg
      r == SHELL_HOOK_ACCEPTED → evidence_register(id)
                                   1 or 0 → print B's registration text
                                   -1     → print error (Guardian already has the ID; a retry will fix it)
      r == SHELL_HOOK_REFUSED  → nothing committed → done
      r == SHELL_HOOK_FAILED   → nothing committed → done. Repeating the command is harmless, but it returns
                                 FAILED again while Guardian is UNAVAILABLE (9.3, 10.4).
 5. Automatic unlock (6.4): only if step 3 or 4 returned 1 from evidence_register() and that commit made
      evidence_is_complete() change from 0 to 1, and request_unlock != NULL
      → clear msg; hooks->request_unlock(ctx, msg, sizeof msg); print msg
 After every hook call: check quit_requested() (6.1 rule 3).
```

### 9.3 Answers to the Consistency Questions

| Question | Answer |
|---|---|
| B registered but Guardian not? | Impossible while hooks are present. B commits only after acceptance. |
| Guardian registered but B not? | Possible only if `evidence_register()` returns `-1` after acceptance. The player repeats the command. Step 2 does not block it (B has no record), Guardian answers `1` again, and B commits. |
| Can the same evidence be resent after a communication failure? | Yes, at the protocol level: nothing was committed locally, so step 2 does not block it. In practice A treats send failure, reply timeout, and peer close as **Guardian unavailable for the session** (10.4). Later attempts return `SHELL_HOOK_FAILED` immediately with a restart message. |
| Can an already registered ID be revalidated or resent? | Not through the Shell (step 2 stops it), and it is not needed: under the invariant, a local record proves Guardian acceptance. |
| Does resending an accepted ID double-count? | No. The Guardian store is a set (7.3), and so is B's registry (4.2). |
| When is registration final? | When Guardian's `REGISTER_RESULT(value = 1, same id)` has arrived **and** `evidence_register()` has returned 1 or 0. |

---

## 10. ShellHooks, Game Monitor Thread, and Guardian Event Handling (A)

### 10.1 Execution Context

| Thread | Owner | Runs | Never does |
|---|---|---|---|
| Main thread | A | ncurses, the game loop, `shell_run()` and its hooks, `shell_set_evidence_access()`, `evidence_*()`, `filesystem_prepare_case()`, `guardian_start()`, `guardian_stop()` | — |
| Game Monitor Thread (A-22–A-26) | A | All other `guardian_*` calls (10.7) | Curses, Shell, Evidence, and Filesystem functions; signal handling |

- Hooks run on the main thread, synchronously, inside `shell_run()`'s command handling.
- While a hook runs, the Shell screen is frozen on its last frame. The Shell shows the status line from 6.1 rule 6 first.
- A must not call any curses function inside a hook. A returns text through `message`, and B prints it (6.6).

### 10.2 One Outstanding Request

A keeps **at most one** Guardian request outstanding at any time: register, unlock, or log. The single request slot in the shared state (10.7) enforces this. As a result:

- The expected reply type is known: `REGISTER_RESULT` for a register request, `UNLOCK_RESULT` for unlock, and `LOG_ENTRY…LOG_END` for log.
- `REGISTER_RESULT.evidence_id` must equal the submitted ID.
- Any other reply type, or a mismatched ID, is a protocol violation and therefore fatal (10.4).
- A finishes a log query (through `LOG_END`) before it enters the Shell, so no log request is outstanding while a hook waits.

### 10.3 Waiting for a Reply (main thread)

```text
lock; if UNAVAILABLE: unlock, return SHELL_HOOK_FAILED
put the request in the request slot (PENDING); broadcast; unlock
deadline = now + GAME_GUARDIAN_REPLY_TIMEOUT_MS   (A-internal constant, 3000 ms, decided)
loop: wait on the condition variable in short slices (A-internal length)
    reply slot filled         → take it; return its result (10.6)
    UNAVAILABLE was set       → return SHELL_HOOK_FAILED
    game_quit_requested()     → cancel the request; return SHELL_HOOK_FAILED (not fatal; Shell will see quit_requested)
    deadline passed           → set UNAVAILABLE (fatal, timeout); cancel the request; return SHELL_HOOK_FAILED
```

The Game Monitor Thread is created with all signals blocked, so signals reach the main thread. The short wait slices let the main thread notice a quit request quickly.

### 10.4 Guardian Availability State (A)

| State | Meaning | Hook behavior |
|---|---|---|
| `READY` | Guardian started and no fatal condition seen | Performs the request through the Game Monitor Thread |
| `UNAVAILABLE` | A fatal condition occurred (11.2) | Returns `SHELL_HOOK_FAILED` at once with a message telling the player Guardian is unavailable and the game must be restarted. No IPC. |

- `UNAVAILABLE` is terminal for the session. A never restarts Guardian.
- Either thread may set it (under the mutex).
- After it is set, the Game Monitor Thread makes no further `guardian_*` calls and only waits for the stop request.

### 10.5 Event Queue (A-internal)

| Property | Definition |
|---|---|
| Owner | A (not a public API). Part of the shared state protected by the A-24 mutex. |
| Writer | The Game Monitor Thread. It queues `FILE_CHANGED` and `ERROR` events, and applies 11.2 classification (setting `UNAVAILABLE` if fatal). |
| Reader | The main thread |
| Capacity | `GAME_EVENT_QUEUE_CAP` = 32 (A-internal constant, decided) |
| Overflow | When the queue is full, drop the oldest non-fatal entry (`FILE_CHANGED`, or a non-fatal `ERROR` such as `GUARDIAN_ERR_LOG`) and increase a dropped-events counter. A fatal `ERROR` entry is never dropped. At most one exists, because the Game Monitor Thread stops calling Guardian after a fatal condition (10.4). Every state effect is applied before queuing, so dropping only loses display. The full record remains in C's runtime log. |
| Display | Only in `HOME`, one message at a time in the house message area (story.md §9.2): after `shell_run()` returns and during exploration. The dropped count is shown as one summary line. Queued events are not shown on the investigation-notebook, accusation, or ending screens. |

Replies to requests (`REGISTER_RESULT`, `UNLOCK_RESULT`, `LOG_*`) go to the reply slot and are never queued.

### 10.6 Hook Behavior (A, main thread)

**`submit_evidence(id)`:**
1. If `UNAVAILABLE` → return FAILED.
2. Request "register `id`" and wait (10.3).
   - The Game Monitor Thread calls `guardian_submit_evidence(id)`. A return of `-1` is fatal, and the result is FAILED.
3. Result `REGISTER_RESULT(id)`:
   - `value = 1` → ACCEPTED.
   - `value = 0` → REFUSED, non-fatal. The message is one line containing Guardian's `message` (`증거로 인정되지 않음`).
     - For `EVIDENCE_ID_NONE` this is the normal answer (9.2 step 1a).
     - For an `EVIDENCE_REQUIRED` ID it indicates that `evidence_policy.h` differs between builds.
   - `value = 1` for `EVIDENCE_ID_NONE` → protocol violation: set `UNAVAILABLE` (fatal), return FAILED.

**`request_unlock()`:**
1. If authorized → return ACCEPTED with "already approved". No IPC.
2. If `UNAVAILABLE` → return FAILED.
3. Request "unlock" and wait (10.3).
   - The Game Monitor Thread calls `guardian_request_unlock()`. A return of `-1` is fatal, and the result is FAILED.
4. Result `UNLOCK_RESULT`:
   - Approved → set authorized, call `shell_set_evidence_access(1)` (main thread), return ACCEPTED.
   - Denied while `evidence_is_complete() == 0` → return REFUSED. This cannot happen with the automatic trigger, which calls the hook only when complete. It is kept as a defensive rule.
   - Denied while `evidence_is_complete() == 1` → the stores disagree: set `UNAVAILABLE` (fatal), return FAILED.

**`quit_requested()`:** returns `game_quit_requested() != 0`.

### 10.7 Game Monitor Thread (A-22–A-26)

The Game Monitor Thread is A's thread in the Game Process. It is the game-side half of monitoring.
- C detects filesystem changes inside the Guardian Process (section 8).
- This thread receives those results, plus all replies, through `guardian_poll_event()`.

| ID | Function | Definition |
|---|---|---|
| A-22 | Thread creation | `pthread_create()` in `game_init()`, after `guardian_start()` (the `fork()` has already happened) and `evidence_init()`, before ncurses (12.1). The main thread blocks all signals with `pthread_sigmask()` around the call, so the new thread inherits a fully blocked mask. If creation fails, `game_init()` fails. |
| A-23 | Monitor loop | `guardian_poll_event()`-based Guardian IPC monitor loop (below). "C의 파일시스템 감시 함수 호출" means `guardian_poll_event()` (confirmed 2026-11-19). It is the only receiver on the Game Process socket end (7.7). |
| A-24 | Shared data protection | One `pthread_mutex_t` plus one `pthread_cond_t` protect: the request slot, the reply slot, the event queue, the dropped counter, the availability state, the log buffer, and the stop flag. Both threads wait on the same condition variable for different predicates: the main thread waits for a reply, and the Game Monitor Thread (only when `UNAVAILABLE`) waits for stop. So every state change uses `pthread_cond_broadcast()`, and every wait re-checks its predicate in a loop. Request-slot states: `EMPTY` → `PENDING` (main) → `SENT` (monitor) → `DONE` (monitor) or `CANCELLED` (main, after quit or timeout) → `EMPTY` (main). No `guardian_*` call and no blocking wait is made while holding the mutex. |
| A-25 | Stop request | `game_shutdown()` sets the stop flag under the mutex and broadcasts the condition variable. The thread exits within one poll slice. |
| A-26 | Join | `pthread_join()` in `game_shutdown()`, before `guardian_stop()` (12.2) |

```text
loop until the stop flag is set:
    lock; if the request slot is PENDING: take it and mark it SENT; unlock
    if a request was taken:
        call guardian_submit_evidence / guardian_request_unlock / guardian_request_log
        -1 → lock; set UNAVAILABLE; broadcast; unlock; continue
    if UNAVAILABLE: lock; wait on the condition variable until the stop flag is set; unlock; continue
    r = guardian_poll_event(slice_ms, &ev)        (slice_ms: A-internal, chosen at implementation, well below 3000 ms)
    r == -1 → lock; set UNAVAILABLE; broadcast; unlock
    r ==  0 → continue
    r ==  1 → lock; then:
        reply expected by the outstanding request (10.2) → store in the reply slot
                                                           (LOG_ENTRY: collect until LOG_END); broadcast
        reply with no outstanding request (cancelled after quit) → discard; the session is ending
        FILE_CHANGED → event queue
        ERROR        → classify (11.2); fatal → set UNAVAILABLE; queue; broadcast
        otherwise    → protocol violation → set UNAVAILABLE; broadcast
      unlock
```

The thread never calls curses, Shell, Evidence, or Filesystem functions, and never calls `guardian_start()` or `guardian_stop()`.

### 10.8 Applying Access Revocation (main thread)

`shell_set_evidence_access()` and the Shell are used only on the main thread. When the main thread observes `UNAVAILABLE`, it calls `shell_set_evidence_access(0)` at the first of these points:
- inside a hook,
- right after `shell_run()` returns,
- on each loop iteration in a non-Shell state.

While the player is in the Shell between hooks, the revocation takes effect at the next of these points. Between hooks no event can enable access, so the invariant "access only after `UNLOCK_RESULT(1)`" (11.1) still holds.

---

## 11. Access Invariants and Error Handling

### 11.1 Invariants

1. Evidence access is enabled **only** after a valid `UNLOCK_RESULT(value = 1)` in the current session.
2. Any fatal Guardian condition makes Guardian `UNAVAILABLE` immediately. The main thread then disables access at the next point listed in 10.8.
3. When access is disabled, the Shell never leaves its current directory inside `Evidence/` (6.2 rule 5).
4. Normal gameplay, including leaving and re-entering the Shell, wrong suspects, and retry, never changes the authorization state or the evidence registries.

### 11.2 Situations

| Situation | Classification | Access | A's action | Game continues? |
|---|---|---|---|---|
| `guardian_start()` returns `-1` | Start failure | Never enabled | Print error to stderr, release resources | **No**, exit before the UI |
| `guardian_submit_evidence()` returns `-1` | Fatal | Disable | `UNAVAILABLE`, hook FAILED | Yes |
| `REGISTER_RESULT value = 0` (including the normal answer for `EVIDENCE_ID_NONE`) | Non-fatal | Unchanged | Hook REFUSED, nothing committed | Yes |
| `REGISTER_RESULT value = 1` for `EVIDENCE_ID_NONE` | Fatal (protocol) | Disable | `UNAVAILABLE`, hook FAILED | Yes |
| `guardian_request_unlock()` returns `-1` | Fatal | Disable | `UNAVAILABLE`, hook FAILED | Yes |
| `UNLOCK_RESULT value = 0`, B incomplete | Defensive (not reachable with automatic unlock) | Stays disabled | Hook REFUSED | Yes |
| `UNLOCK_RESULT value = 0`, B complete | Fatal (inconsistency) | Disable | `UNAVAILABLE`, hook FAILED | Yes |
| Reply timeout | Fatal | Disable | `UNAVAILABLE` | Yes |
| Unexpected reply or ID mismatch | Fatal (protocol) | Disable | `UNAVAILABLE` | Yes |
| `guardian_poll_event()` returns `-1` (child exited, socket closed or failed) | Fatal | Disable | `UNAVAILABLE`, message | Yes |
| `GUARDIAN_EVENT_ERROR` `IPC` / `INVALID_MESSAGE` | Fatal | Disable | `UNAVAILABLE`, message | Yes |
| `GUARDIAN_EVENT_ERROR` `MONITOR` / `LOG` | Non-fatal | Unchanged | Queue message | Yes |
| Fatal condition during `ACCUSATION` / `ENDING` / retry | Fatal | Disable (no gameplay effect: the note was already read) | `UNAVAILABLE`, keep accusation state | Yes |
| `guardian_stop()` child does not exit in time | Shutdown | Already disabled | `SIGKILL` + `waitpid` inside C | Shutdown continues |

"Game continues" for a fatal condition means the player can still move around and quit. Further registration or unlock attempts return FAILED with a restart message.

### 11.3 Normal Versus Abnormal Termination

| Kind | Trigger | Handling |
|---|---|---|
| Normal | Player quits, CASE CLOSED ends the game, `SIGINT`/`SIGTERM`/`SIGHUP` (Shell returns `SHELL_EXIT_QUIT`) | Full order in 12.2. Exit code 0, or 128 + signal number. |
| Guardian abnormal exit | Child crashes or is killed | 11.2 fatal handling. At shutdown `guardian_stop()` still reaps the child. |
| Game abnormal exit | Game process killed (`SIGKILL`) | No cleanup runs. The child sees EOF and exits (3.8 rule 3). |

### 11.4 Return Value Summary

| Function | Success | Other |
|---|---|---|
| `guardian_start`, `guardian_submit_evidence`, `guardian_request_unlock`, `guardian_request_log` | `0` | `-1` error |
| `guardian_poll_event` | `1` event | `0` none or `EINTR`, `-1` error |
| `evidence_init` | `0` | `-1` |
| `evidence_register` | `1` new | `0` already, `-1` error |
| `evidence_is_registered`, `evidence_is_complete` | `1` yes | `0` no, `-1` bad argument (`is_registered` only) |
| `filesystem_prepare_case`, `shell_set_evidence_access` | `0` | `-1` |
| `shell_run` | `enum ShellExit` | — |
| `ShellHooks.submit_evidence`, `ShellHooks.request_unlock` | `enum ShellHookResult` | — |
| `ShellHooks.quit_requested` | nonzero = quit | `0` = continue |

---

## 12. Process Lifecycle (A)

### 12.1 Initialization (`game_init()`)

1. `setlocale(LC_ALL, "")`
2. `filesystem_prepare_case("data/case01")`. On failure, exit.
3. `guardian_start("data/case01/Evidence")`. This is the `fork()`, and no thread exists yet. On failure, exit.
4. Install game signal handlers (`SIGINT`, `SIGTERM`, `SIGHUP`; no `SA_RESTART`).
5. `evidence_init()`. On failure, run `game_shutdown()` and exit.
6. Evidence access stays disabled (the default; no call needed).
7. Create the Game Monitor Thread (A-22) with all signals blocked in it (10.7). On failure, run `game_shutdown()` and exit.
8. ncurses initialization.

### 12.2 Termination (`game_shutdown()`, safe to call more than once)

1. `shell_set_evidence_access(0)`
2. If the Game Monitor Thread was created: stop request (A-25), then `pthread_join()` (A-26)
3. `guardian_stop()` if Guardian started (also when it is `UNAVAILABLE`)
4. `evidence_cleanup()` if initialized
5. ncurses shutdown (`endwin`, `delscreen`)

---

## 13. End-to-End Flow (story.md §8.1)

```text
BRIEFING (case briefing, once at startup) ─(Enter)─▶ HOME
HOME ─(E at computer)─▶ SHELL
HOME ─(Tab)─▶ INVESTIGATION (investigation notebook, A-13) ─(Tab)─▶ HOME
SHELL: investigate (ls/cd/cat/stat/timeline/relate); Evidence/ denied
       register FILE ×n  → 9.2 (wrong file → Guardian "증거로 인정되지 않음" + "다른 증거를 등록해 주세요.")
       third accepted + committed → automatic request_unlock (6.4) → approved → access enabled in the hook
       exit              → HOME (access kept) → E → SHELL
       cat Evidence/account_handover_note.txt → viewer → close → Evidence screen
       → SHELL_EXIT_NOTE_CLOSED
ACCUSATION: 김성윤 / 강민호 / 최형우
   김성윤 → ENDING_CLOSED (CASE CLOSED, summary) → shutdown
   other  → ENDING_UNRESOLVED (CASE UNRESOLVED) → "다시 추리하기" → ACCUSATION
            (registries, authorization, investigation progress kept)
```

The accusation, verdict, endings, and retry are A-internal and use no other module's API.

---

## 14. Integration Rules and Tests

### 14.1 Rules

- Header declarations and implementations match section 2 exactly.
- The root Makefile (A) builds every module and adds `-pthread` when Guardian is linked.
- API changes follow these steps: give the reason, list affected modules, get owner agreement, update this document and its history, update the headers and code, test.

### 14.2 Integration Checklist

- [ ] With `TZ=UTC`, `stat` on the company access record shows `2026-11-13 21:50:00` KST, and the file's raw mtime is `1794574200`.
- [ ] At `guardian_start()` the Game Process has one thread. After `game_init()` it has exactly two (main thread and Game Monitor Thread), and the Guardian child exists.
- [ ] Only the Game Monitor Thread calls `guardian_submit_evidence` / `request_unlock` / `request_log` / `poll_event` (instrumented build or review).
- [ ] Signals (Ctrl+C) are delivered to the main thread, not the Game Monitor Thread.
- [ ] `game_shutdown()` stops and joins the Game Monitor Thread before `guardian_stop()`. No thread remains.
- [ ] A `guardian_start()` failure path leaks nothing (fds, child).
- [ ] Wrong-file registration sends `EVIDENCE_ID_NONE`, prints Guardian's `증거로 인정되지 않음` and then `다른 증거를 등록해 주세요.`, and changes nothing (Guardian count unchanged).
- [ ] With `TZ=UTC`, `timeline` lists files in KST time order. With access disabled, neither `timeline` nor `relate` shows anything under `Evidence/`.
- [ ] E-01, E-02, E-03 each go: hook → `REGISTER_RESULT(1, same id)` → local commit.
- [ ] A repeated registration stops at step 2 and makes no IPC.
- [ ] Simulated reply timeout: nothing committed, Guardian `UNAVAILABLE`, access disabled, later hooks FAILED.
- [ ] Simulated `evidence_register() == -1` after acceptance: the retry converges and the Guardian count stays 3.
- [ ] Guardian denies `MSG_UNLOCK_REQUEST` with fewer than three IDs (C driver test).
- [ ] Accepting and committing the third ID triggers exactly one automatic `request_unlock` in the same command. Access is enabled inside the hook. Evidence is denied before that point.
- [ ] With the third commit failing once (`evidence_register() == -1`), no unlock is sent. The retry commits and triggers unlock once.
- [ ] Access persists after `exit` and re-entry and after a wrong-suspect retry.
- [ ] Revoking access while inside `Evidence/` moves the Shell's current directory to the root.
- [ ] Opening the note does not return. Closing returns `SHELL_EXIT_NOTE_CLOSED`.
- [ ] Ctrl+C in the house, in the Shell, and during a hook wait → clean shutdown, child reaped.
- [ ] Killing the child → `UNAVAILABLE`, access disabled, the game can still quit cleanly.
- [ ] Killing the game with `SIGKILL` → the child exits (no orphan).
- [ ] A file change in `data/case01/Evidence/` → `FILE_CHANGED` queued and shown after the Shell, plus a runtime log entry.
- [ ] `guardian_request_log()` → n entries and `LOG_END(n)`. The log is invisible from the Shell.
- [ ] `guardian_stop()` → Guardian Monitor Thread joined in the child, child reaped, no fd leaks (`/proc/<pid>/fd`).
- [ ] Full build with no warnings. Full story.md §8.1 run from step 1 to 17.

---

## 15. Open Items

Items 1–5 and 7 were closed in r4 by the team decisions of 2026-11-23. Item 6 was closed in the final cleanup (2026-11-29).

| # | Item | Status |
|---|---|---|
| 1 | Registration command name | **Decided:** `register FILE` (6.3) |
| 2 | Note viewer close key; whether the Shell waits for a key after redrawing the Evidence screen | **Decided:** close key `q`, with `q: 닫기` shown at the bottom (6.5). **Open:** whether the Shell waits for a key after the redraw (B with A) |
| 3 | Wrong-file message presentation | **Decided:** Guardian judges `EVIDENCE_ID_NONE` as `증거로 인정되지 않음`; the Shell prints the result as one line, then `다른 증거를 등록해 주세요.` (6.3, 9.2) |
| 4 | Whether `stat` shows `atime` / `ctime` (5.4) | **Decided:** `mtime` only (5.4) |
| 5 | The `HOME` shortcut key that opens the A-13 investigation notebook (`INVESTIGATION` state), and how that screen is closed | **Decided:** `Tab` opens it from `HOME`, and `Tab` closes it (1.4) |
| 6 | The development and demonstration access method for the runtime Guardian log (C-32). It must not become a player-facing feature. | **Decided:** read the runtime log file `logs/guardian.log` (4.7) outside the game; `guardian_request_log()` stays a development path with no player key |
| 7 | `GUARDIAN_STOP_TIMEOUT_MS`, runtime log path, and log format | **Decided:** 2000 ms, then `SIGKILL` (3.7); `logs/guardian.log` (4.7); one text line `[시각] 종류 내용` per entry (7.6) |

---

## 16. References

- `docs/story.md`: story and gameplay (authoritative for those)
- `docs/development.md`: work items, order, tests
- `docs/interfaces.md`: this document (authoritative for module contracts)
- `docs/architecture.md`: planned, not written

**End of Specification**
