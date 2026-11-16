# CASE ZERO — Module Interface Specification

**Project:** CASE ZERO
**Course:** ELEC462 System Programming
**Team:** 13
**Version:** 2.0
**Environment:** Ubuntu 24.04 / WSL2
**Language:** C

> This document defines the public interfaces between CASE ZERO modules, including function prototypes, shared data structures, IPC messages, event handling, and return value conventions. All team members and AI coding agents must follow this specification.

---

## 1. Interface Design Principles

### 1.1 General Rules

1. Each module must provide a public header file (`.h`).
2. Other modules must include the public header to use its functions.
3. Modules must not directly include another module's implementation file (`.c`).
4. Public function names, return types, and parameters must not be changed without agreement.
5. API changes must be communicated to all affected module owners.
6. Shared data structures must have a single authoritative definition.
7. Every public function must have clearly defined success and failure conditions.
8. Module implementations must follow the interfaces defined in this document.
9. All IPC messages must follow the message format and communication rules specified here.

### 1.2 Module Ownership

| Module | Owner | Directory |
|---|---|---|
| Game | A — 김민재 | `src/game/` |
| Shell | B — 김도연 | `src/shell/` |
| Filesystem | B — 김도연 | `src/filesystem/` |
| Evidence | B — 김도연 | `src/evidence/` |
| Timeline | B — 김도연 | `src/timeline/` |
| Guardian | C — 이은호 | `src/guardian/` |

### 1.3 Module Responsibilities

**A — Game**

- Game UI and game state management
- Player movement and interaction
- Shell integration
- Evidence API integration
- Guardian API integration
- Guardian event handling
- Evidence access control integration
- Overall program integration

**B — Shell, Filesystem, Evidence**

- Shell implementation
- Sandboxed filesystem access
- File metadata analysis
- Evidence validation and registration
- Timeline management
- Evidence access control inside Shell

**C — Guardian**

- Guardian Process creation and termination
- IPC communication
- Evidence ID registration and authentication
- Monitor Thread management
- inotify-based file monitoring
- Guardian event generation
- Guardian logging

---

## 2. Shared Data Types

### 2.1 GuardianEvent

File: `src/guardian/guardian.h`

```c
typedef struct {
    int type;
    int value;
    char message[128];
} GuardianEvent;
```

Purpose:

`GuardianEvent` is the application-level event structure returned to the Game module through `guardian_poll_event()`.

It is not transmitted directly through IPC.

Event types:

```c
enum {
    GUARDIAN_EVENT_FILE_CHANGED = 1,
    GUARDIAN_EVENT_REGISTER_RESULT,
    GUARDIAN_EVENT_UNLOCK_RESULT,
    GUARDIAN_EVENT_ERROR
};
```

Field definitions:

| Field | Meaning |
|---|---|
| `type` | Event type |
| `value` | Event result, status, or event-specific value |
| `message` | Event description |

Value conventions:

| Event | `value` |
|---|---|
| `GUARDIAN_EVENT_FILE_CHANGED` | File change event type |
| `GUARDIAN_EVENT_REGISTER_RESULT` | 1: registration accepted, 0: rejected |
| `GUARDIAN_EVENT_UNLOCK_RESULT` | 1: approved, 0: denied |
| `GUARDIAN_EVENT_ERROR` | Error code |

### 2.2 GuardianMessage

File: `src/guardian/ipc.h`

```c
typedef struct {
    int type;
    int value;
    char evidence_id[16];
    char data[128];
} GuardianMessage;
```

Purpose:

`GuardianMessage` is the fixed-size message structure used for communication between Game Process and Guardian Process.

Field definitions:

| Field | Meaning |
|---|---|
| `type` | Message type |
| `value` | Result, status, or event-specific value |
| `evidence_id` | Evidence identifier |
| `data` | Additional information or description |

Rules:

- All IPC messages must use `GuardianMessage`.
- Both processes must use the same structure definition.
- `GuardianMessage` is transmitted using `sizeof(GuardianMessage)`.
- String fields must be NUL-terminated.
- The receiver must validate message types and string termination.
- `GuardianMessage` and `GuardianEvent` must not be duplicated or confused.

---

## 3. Guardian API

**Owner:** C
**Caller:** A
**Header:** `src/guardian/guardian.h`

```c
#ifndef GUARDIAN_H
#define GUARDIAN_H

typedef struct {
    int type;
    int value;
    char message[128];
} GuardianEvent;

enum {
    GUARDIAN_EVENT_FILE_CHANGED = 1,
    GUARDIAN_EVENT_REGISTER_RESULT,
    GUARDIAN_EVENT_UNLOCK_RESULT,
    GUARDIAN_EVENT_ERROR
};

int guardian_start(const char *watch_path);

int guardian_submit_evidence(const char *evidence_id);

int guardian_request_unlock(void);

int guardian_poll_event(int timeout_ms, GuardianEvent *event);

void guardian_stop(void);

#endif
```

### 3.1 guardian_start()

```c
int guardian_start(const char *watch_path);
```

Purpose:

Starts the Guardian Process and initializes its monitoring system.

Responsibilities:

1. Create an IPC channel using `socketpair()`.
2. Create the Guardian Process using `fork()`.
3. Close unused IPC file descriptors in both processes.
4. Send `MSG_START` containing the monitoring path.
5. Initialize the monitoring system in the Guardian Process.
6. Create the Monitor Thread.
7. Receive the initialization result through `MSG_START_RESULT`.

Return values:

- `0`: Guardian initialized successfully.
- `-1`: Initialization failure, process creation failure, communication failure, or initialization timeout.

Rules:

- `watch_path` must be a valid, NUL-terminated path.
- The path must fit inside `GuardianMessage.data`.
- The maximum path length is 127 bytes.
- Guardian must be fully initialized before `guardian_start()` returns success.
- `guardian_start()` must synchronously receive and consume `MSG_START_RESULT`.
- `MSG_START_RESULT` must not be exposed through `guardian_poll_event()`.
- The Game Process must not start other threads before Guardian initialization when using this fork-based architecture.

### 3.2 guardian_submit_evidence()

```c
int guardian_submit_evidence(const char *evidence_id);
```

Purpose:

Sends a validated evidence ID from Game Process to Guardian Process.

Responsibilities:

1. Validate the argument.
2. Create a `MSG_REGISTER_EVIDENCE` message.
3. Send the message through IPC.
4. Guardian receives and processes the evidence ID.
5. Guardian returns `MSG_REGISTER_RESULT`.

Return values:

- `0`: IPC message sent successfully.
- `-1`: Invalid argument or communication failure.

Important:

A return value of `0` means only that the IPC message was sent successfully.

It does not guarantee that Guardian accepted the evidence ID.

The actual registration result is delivered asynchronously through `GUARDIAN_EVENT_REGISTER_RESULT`.

Duplicate evidence IDs must not be registered more than once.

Only evidence validated by B may be submitted to Guardian.

### 3.3 guardian_request_unlock()

```c
int guardian_request_unlock(void);
```

Purpose:

Requests authorization to access protected Evidence.

Responsibilities:

1. Send `MSG_UNLOCK_REQUEST`.
2. Guardian checks the required evidence IDs.
3. Guardian sends `MSG_UNLOCK_RESULT`.

Return values:

- `0`: Request successfully transmitted.
- `-1`: Request transmission failure.

The actual authorization result must be received through `guardian_poll_event()`.

A successful request transmission does not mean authorization has been granted.

### 3.4 guardian_poll_event()

```c
int guardian_poll_event(int timeout_ms, GuardianEvent *event);
```

Purpose:

Receives asynchronous Guardian events and converts IPC messages into `GuardianEvent`.

Return values:

- `1`: Event received successfully.
- `0`: Timeout; no event received.
- `-1`: Invalid argument or communication error.

Timeout rules:

| `timeout_ms` | Behavior |
|---|---|
| `0` | Return immediately if no event is available |
| Positive | Wait for the specified number of milliseconds |
| `-1` | Wait indefinitely |

Rules:

- `event` must not be `NULL`.
- The function must convert received `GuardianMessage` data into `GuardianEvent`.
- IPC messages must be validated before conversion.
- Unknown message types must be treated as errors.
- The function must not silently discard important registration or authorization results.

The Game module should normally use non-blocking polling (`timeout_ms = 0`) inside the game loop to prevent the UI from freezing.

Event delivery rules:

- Each call to `guardian_poll_event()` receives at most one IPC message.
- Unprocessed messages remain buffered in the `SOCK_SEQPACKET` socket until received.
- Registration results, authorization results, file-change events, and error notifications must not be intentionally discarded.
- IPC buffer exhaustion or communication failure must be reported as an error.

### 3.5 guardian_stop()

```c
void guardian_stop(void);
```

Purpose:

Terminates Guardian and releases all associated resources.

Termination sequence:

1. Game sends `MSG_SHUTDOWN`.
2. Guardian requests Monitor Thread termination.
3. Guardian waits for the Monitor Thread using `pthread_join()`.
4. Guardian closes inotify resources.
5. Guardian closes its IPC file descriptor.
6. Guardian Process terminates.
7. Game waits for the child process using `waitpid()`.
8. Game closes remaining IPC resources.

`guardian_stop()` must be called during normal game termination if Guardian was successfully started.

---

## 4. Evidence API

**Owner:** B
**Caller:** A
**Header:** `src/evidence/evidence.h`

```c
#ifndef EVIDENCE_H
#define EVIDENCE_H

int evidence_init(void);

int evidence_register(const char *evidence_id);

int evidence_is_complete(void);

void evidence_cleanup(void);

#endif
```

### 4.1 evidence_init()

```c
int evidence_init(void);
```

Purpose:

Initializes the evidence management system.

Return values:

- `0`: Success.
- `-1`: Initialization failure.

### 4.2 evidence_register()

```c
int evidence_register(const char *evidence_id);
```

Purpose:

Validates and registers an evidence ID in the Game Process.

Responsibilities:

1. Validate the evidence ID.
2. Check whether the ID is part of the required evidence list.
3. Check for duplicate registration.
4. Register a new valid evidence ID.

Required evidence:

```text
E-01
E-02
E-03
```

Return values:

- `1`: New evidence successfully registered.
- `0`: Evidence already registered.
- `-1`: Invalid ID or registration failure.

Rules:

- Only B's validation logic may authorize evidence registration.
- Opening or reading a file must not automatically register it.
- Duplicate IDs must not increase the registered evidence count.

### 4.3 evidence_is_complete()

```c
int evidence_is_complete(void);
```

Purpose:

Checks whether all required evidence has been registered.

Return values:

- `1`: All required evidence registered.
- `0`: Required evidence is incomplete.

### 4.4 evidence_cleanup()

```c
void evidence_cleanup(void);
```

Purpose:

Releases resources used by the evidence management system.

---

## 5. Shell API

**Owner:** B
**Caller:** A
**Header:** `src/shell/shell.h`

Existing API:

```c
#ifndef CASE01_SHELL_H
#define CASE01_SHELL_H

int shell_run(const char *case_directory);

int shell_set_evidence_access(int enabled);

#endif
```

### 5.1 shell_run()

```c
int shell_run(const char *case_directory);
```

Purpose:

Runs the sandboxed investigation Shell.

The existing function signature must be preserved.

Return values:

- `0`: Shell terminated normally.
- `-1`: Shell root directory could not be opened.

### 5.2 shell_set_evidence_access()

```c
int shell_set_evidence_access(int enabled);
```

Purpose:

Controls access to the protected Evidence directory inside the custom Shell.

Parameters:

- `enabled = 0`: Deny Evidence access.
- `enabled = 1`: Allow Evidence access.

Return values:

- `0`: Access state changed successfully.
- `-1`: Invalid argument or internal error.

Rules:

1. Evidence access must be disabled by default.
2. A calls this function after receiving Guardian authorization results.
3. Guardian approval allows A to enable Evidence access.
4. Guardian denial must keep Evidence access disabled.
5. Guardian communication failure must disable Evidence access.
6. Shell must enforce this state when processing file access commands.
7. `shell_run()` must start with Evidence access disabled.
8. All commands that can access files or directories, including `ls`, `cd`, `cat`, and `stat`, must enforce the Evidence access state.
9. This API controls the game's internal Shell logic and does not modify actual Linux filesystem permissions.

B is responsible for implementing the access control logic.

A is responsible for connecting Guardian authorization results to this API.

---

## 6. IPC Specification

**Owner:** C

### 6.1 Communication Method

The system uses:

```c
socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv);
```

Characteristics:

- Bidirectional local process communication
- Message-oriented transmission
- No external network server required
- Message boundaries are preserved

### 6.2 Message Types

File: `src/guardian/ipc.h`

```c
#ifndef IPC_H
#define IPC_H

typedef struct {
    int type;
    int value;
    char evidence_id[16];
    char data[128];
} GuardianMessage;

enum {
    MSG_START = 1,
    MSG_START_RESULT,
    MSG_REGISTER_EVIDENCE,
    MSG_REGISTER_RESULT,
    MSG_UNLOCK_REQUEST,
    MSG_SHUTDOWN,
    MSG_FILE_CHANGED,
    MSG_UNLOCK_RESULT,
    MSG_ERROR
};

#endif
```

Message definitions:

| Message | Direction | Description |
|---|---|---|
| `MSG_START` | Game → Guardian | Guardian initialization request |
| `MSG_START_RESULT` | Guardian → Game | Initialization result |
| `MSG_REGISTER_EVIDENCE` | Game → Guardian | Evidence registration request |
| `MSG_REGISTER_RESULT` | Guardian → Game | Evidence registration result |
| `MSG_UNLOCK_REQUEST` | Game → Guardian | Authorization request |
| `MSG_UNLOCK_RESULT` | Guardian → Game | Authorization result |
| `MSG_SHUTDOWN` | Game → Guardian | Guardian termination request |
| `MSG_FILE_CHANGED` | Guardian → Game | File modification event |
| `MSG_ERROR` | Guardian → Game | Error notification |

### 6.3 Message Value Conventions

| Message | `value` |
|---|---|
| `MSG_START` | Unused |
| `MSG_START_RESULT` | 1: Success, 0: Failure |
| `MSG_REGISTER_EVIDENCE` | Unused |
| `MSG_REGISTER_RESULT` | 1: Accepted, 0: Rejected |
| `MSG_UNLOCK_REQUEST` | Unused |
| `MSG_UNLOCK_RESULT` | 1: Approved, 0: Denied |
| `MSG_SHUTDOWN` | Unused |
| `MSG_FILE_CHANGED` | File change event type |
| `MSG_ERROR` | Error code |

### 6.4 Message Field Conventions

`evidence_id`:

- Used by `MSG_REGISTER_EVIDENCE`.
- Must contain a valid evidence ID.
- Must be NUL-terminated.

`data`:

- Used by `MSG_START` to carry the monitoring path.
- Used by response and event messages to carry descriptions or additional information.
- Must be NUL-terminated.
- Maximum string length is 127 bytes.

Unused fields must be initialized to zero.

### 6.5 Message Flow

**Guardian Initialization**

```text
Game Process
    |
    | MSG_START
    | data = watch_path
    v
Guardian Process
    |
    | Initialize inotify
    | Create Monitor Thread
    |
    v
MSG_START_RESULT
    |
    v
Game Process
```

**Evidence Registration**

```text
Game Process
    |
    | MSG_REGISTER_EVIDENCE
    | evidence_id = "E-01"
    v
Guardian Process
    |
    | Validate evidence ID
    | Store unique ID
    |
    v
MSG_REGISTER_RESULT
    |
    v
Game Process
```

**Unlock Request**

```text
Game Process
    |
    | MSG_UNLOCK_REQUEST
    v
Guardian Process
    |
    | Check E-01, E-02, E-03
    |
    +---- Missing Evidence ----> DENIED
    |
    +---- All Registered ------> APPROVED
    |
    v
MSG_UNLOCK_RESULT
    |
    v
Game Process
```

### 6.6 IPC Rules

1. All messages must use `GuardianMessage`.
2. All messages must be sent and received using `sizeof(GuardianMessage)`.
3. The receiver must validate the received message size.
4. All string fields must be NUL-terminated.
5. Invalid message types must be rejected.
6. IPC failures must not cause uncontrolled program termination.
7. Message transmission success must be distinguished from request processing success.
8. The Guardian Process must not trust arbitrary evidence IDs without validation.
9. Both processes must initialize unused fields to zero.
10. The `SOCK_SEQPACKET` message boundary must be preserved.
11. Receivers must use `recvmsg()` or an equivalent method that detects truncated packets.
12. Receivers must reject packets whose received size is not exactly `sizeof(GuardianMessage)`.
13. Receivers must check `MSG_TRUNC` and reject truncated packets.

---

## 7. Monitor Interface

**Owner:** C
**Execution:** Guardian Process
**Directory:** `src/guardian/`

The Monitor module runs inside the Guardian Process.

Responsibilities:

- Initialize file monitoring.
- Register inotify watches.
- Detect file creation.
- Detect file modification.
- Detect file deletion.
- Generate file change events.
- Release monitoring resources.

Monitoring target:

```text
data/case01/Evidence/
```

Required technologies:

```c
inotify_init1()
inotify_add_watch()
read()
poll()
pthread_create()
pthread_join()
```

### 7.1 Monitor Thread Rules

1. Guardian Process creates the Monitor Thread.
2. Monitor Thread runs independently from the Guardian IPC handler.
3. Monitor Thread must not directly modify Game Process state.
4. Monitor Thread reports file events to the Guardian IPC handler.
5. Guardian IPC handler sends `MSG_FILE_CHANGED` to Game Process.
6. Guardian Process is responsible for Monitor Thread termination.
7. All inotify file descriptors and related resources must be released.

### Internal Monitor-to-Handler Communication

The Monitor Thread reports detected events to the Guardian IPC handler through an internal pipe.

- The pipe is created and owned by the Guardian Process.
- The Monitor Thread writes event records to the pipe.
- The Guardian IPC handler monitors the pipe and Game IPC socket using `poll()`.
- The IPC handler reads pipe events and converts them into `MSG_FILE_CHANGED` messages.
- The Monitor Thread must not write directly to the Game IPC socket.
- Pipe creation, read/write errors, and descriptor cleanup are handled by C.
- The pipe is closed only after the Monitor Thread has terminated.

The internal pipe is an implementation detail of the Guardian Process and is not part of the public Game-to-Guardian IPC protocol.

A must not create or directly control the Monitor Thread.

### 7.2 File Change Event Types

The following event categories should be distinguished:

- File created
- File modified
- File deleted

The exact inotify event masks and their conversion into the `MSG_FILE_CHANGED.value` field are implemented by C.

---

## 8. Evidence Registration and Authentication Flow

Evidence validation is handled by B.

Guardian authentication is handled by C.

Game flow integration is handled by A.

### 8.1 Registration Flow

```text
Player
  |
  v
Investigate File
  |
  v
B: Validate Evidence Content
  |
  v
evidence_register()
  |
  v
A: Receive Validation Result
  |
  +---- Invalid ----> Continue Investigation
  |
  +---- Duplicate --> No New Registration
  |
  v
guardian_submit_evidence()
  |
  v
C: Receive MSG_REGISTER_EVIDENCE
  |
  v
C: Store Unique Evidence ID
  |
  v
MSG_REGISTER_RESULT
  |
  v
A: guardian_poll_event()
  |
  v
Registration Result
```

### 8.2 Authentication Flow

```text
Game Process
  |
  v
Check evidence_is_complete()
  |
  +---- NO ----> Continue Investigation
  |
  +---- YES ---> guardian_request_unlock()
                     |
                     v
                 Guardian
                     |
                     v
             Check E-01, E-02, E-03
                     |
                     v
               MSG_UNLOCK_RESULT
                     |
                     v
             guardian_poll_event()
                     |
              +------+------+
              |             |
            DENIED        APPROVED
              |             |
              v             v
       Shell Access    Shell Access
          BLOCKED         ALLOWED
```

### 8.3 Important Rules

- B must validate evidence before A submits its ID to Guardian.
- C checks evidence IDs but does not judge the story or identify the culprit.
- Duplicate evidence IDs count only once.
- All three required IDs must be registered before authorization is granted.
- Guardian authorization must be received before protected Evidence access is enabled.
- A is responsible for updating Shell access state.
- Guardian communication errors must result in protected Evidence access being denied.
- Registration and authorization results must be handled as separate events.

---

## 9. Process and Thread Lifecycle

### 9.1 Initialization Order

The Game Process must initialize Guardian before creating other application threads.

Initialization sequence:

1. Game starts.
2. A calls `guardian_start()`.
3. C creates an IPC channel using `socketpair()`.
4. C creates the Guardian Process using `fork()`.
5. Parent and child close unused IPC file descriptors.
6. Game sends `MSG_START` with the monitoring path.
7. Guardian initializes inotify.
8. Guardian creates the Monitor Thread using `pthread_create()`.
9. Guardian sends `MSG_START_RESULT`.
10. Game continues initialization after successful confirmation.

### 9.2 Termination Order

Termination sequence:

1. Game disables protected Evidence access.
2. Game sends `MSG_SHUTDOWN`.
3. Guardian requests Monitor Thread termination.
4. Guardian joins the Monitor Thread using `pthread_join()`.
5. Guardian releases inotify resources.
6. Guardian closes its IPC file descriptor.
7. Guardian Process terminates.
8. Game collects the child process using `waitpid()`.
9. Game closes remaining IPC file descriptors.
10. Game releases Evidence and other application resources.

### 9.3 Ownership

| Resource | Owner |
|---|---|
| Game Process | A |
| Guardian Process | C |
| Monitor Thread | C |
| IPC channel | C |
| inotify resources | C |
| Evidence registration state | B |
| Shell access state | B |
| Game authorization state | A |

---

## 10. Error Handling

### 10.1 General Rules

1. Invalid pointers must be rejected.
2. Invalid evidence IDs must be rejected.
3. Duplicate evidence IDs must not be counted twice.
4. IPC failures must not be treated as success.
5. File descriptors must be closed when initialization fails.
6. Thread creation failure must cause Guardian initialization to fail.
7. Guardian Process termination must be detected.
8. Guardian communication failure must disable protected Evidence access.
9. Authorization must not be assumed before receiving a valid response.
10. All dynamically allocated memory and system resources must be released.

### 10.2 Guardian Error Conditions

Examples:

- `socketpair()` failure
- `fork()` failure
- Guardian initialization failure
- `pthread_create()` failure
- `inotify_init1()` failure
- `inotify_add_watch()` failure
- IPC send or receive failure
- Invalid IPC message
- Guardian Process termination

When Guardian fails, the Game Process must not grant protected Evidence access.

### 10.3 Return Value Convention

| Return value | Meaning |
|---|---|
| `0` | Success or request transmission success |
| `1` | New evidence registration or event reception |
| `-1` | Error |
| `0` in `evidence_is_complete()` | Required evidence incomplete |
| `0` in `guardian_poll_event()` | Timeout |

Function-specific return rules take priority over this general table.

---

## 11. Integration Rules

### 11.1 Header Files

- Public APIs must be declared in header files.
- All header files must use include guards.
- Shared structures must not be defined multiple times.
- Modules must not depend on other modules' internal implementation details.
- Header declarations and implementation signatures must match.

### 11.2 Source Files

- Each `.c` file must implement its own module.
- Other modules' `.c` files must not be included directly.
- The project must be built using the root Makefile.
- All modules must be compiled and linked through the project build configuration.

### 11.3 API Changes

When a public API must change:

1. Explain the reason for the change.
2. Identify affected modules.
3. Discuss the change with relevant owners.
4. Update the interface specification.
5. Update the header and implementation together.
6. Test all affected modules.
7. Commit and share the change with the team.

### 11.4 Integration Test Checklist

- [ ] `guardian_start()` succeeds.
- [ ] Guardian Process is created.
- [ ] Guardian initialization response is received.
- [ ] IPC message transmission works.
- [ ] Evidence registration works.
- [ ] Duplicate evidence registration is handled correctly.
- [ ] Registration result events are received.
- [ ] Incomplete evidence causes authorization denial.
- [ ] Complete evidence causes authorization approval.
- [ ] `guardian_poll_event()` handles events and timeouts.
- [ ] File modification events are detected.
- [ ] Guardian logs are recorded.
- [ ] Shell Evidence access is disabled by default.
- [ ] Shell Evidence access is enabled after authorization.
- [ ] Shell Evidence access is disabled after denial or communication failure.
- [ ] `guardian_stop()` terminates Guardian correctly.
- [ ] Monitor Thread is joined.
- [ ] Guardian Process is collected.
- [ ] All file descriptors and resources are released.
- [ ] Full program builds and runs successfully.

---

## 12. AI Agent Instructions

All AI coding agents must follow these rules.

1. Read `development.md` and `interfaces.md` before modifying code.
2. Inspect the actual repository structure and current source files.
3. Follow the assigned module ownership.
4. Do not change public APIs without agreement.
5. Do not implement another module's internal functionality.
6. Use public APIs to communicate between modules.
7. If an API is missing, propose the required interface to the responsible owner.
8. Compile and test after implementation.
9. Do not report untested functionality as completed.
10. Report modified files, implemented functionality, test results, and remaining issues.
11. Keep the implementation consistent with the shared interface specification.

---

## 13. Reference Documents

- `docs/development.md`: Overall development direction, team responsibilities, and collaboration rules.
- `docs/interfaces.md`: Public APIs, shared data structures, IPC, and module integration rules.
- `docs/architecture.md`: Detailed system architecture.
- `docs/story.md`: Story background, evidence, and incident timeline.

All developers must refer to these documents during implementation.

**The core principle of this specification is to maintain consistent module interfaces so that each team member can develop independently and integrate their work into one functioning system.**

**End of Specification**