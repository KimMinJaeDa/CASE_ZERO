# CASE ZERO - Project Instructions

## 1. Project Overview

CASE ZERO is a Linux terminal-based digital forensic mystery game developed for the ELEC462 System Programming team project.

The player investigates a crime scene, explores the victim's computer through a custom Linux-like shell, collects and registers evidence, reconstructs the incident timeline, and identifies the culprit.

### Development Environment
- OS: Ubuntu 24.04 (WSL2)
- Language: C
- Compiler: GCC
- UI: ncursesw
- Concurrency: pthread
- File monitoring: inotify
- IPC: UNIX domain socketpair with SOCK_SEQPACKET
- Build: Makefile

## 2. Team Structure and Responsibilities

The project has three development roles.

### A - Game Integration
The user is responsible for A.

A's responsibilities:
- Game UI and ncurses interface
- Player movement and interaction
- Game state management
- Story progression and gameplay integration
- Shell integration
- Evidence and Guardian API integration
- Overall game flow and integration testing

### B - Shell and Evidence
B is responsible for:
- Custom shell
- Filesystem
- Evidence implementation
- Timeline implementation

### C - Guardian
C is responsible for:
- Guardian process
- IPC handling
- Monitor thread
- inotify monitoring
- Guardian logging

### Responsibility Boundary
Only work within A's assigned scope.

Do not create, modify, or refactor files belonging to B or C without explicit authorization from the user and agreement with the responsible team member.

If A's implementation requires a change to another module:
1. Identify the missing functionality or API.
2. Explain why the change is necessary.
3. Propose the required interface.
4. Ask the user to coordinate with the responsible member.

Never silently change another module's API or implementation.

## 3. Decision-Making and Approval Rules

The user is the project director and has final decision-making authority.

Claude Code is an implementation agent, not an autonomous game designer.

### Mandatory Rules
- Do not independently invent or modify the story.
- Do not change characters, motives, clues, evidence, or the incident timeline without approval.
- Do not independently change gameplay mechanics or progression.
- Do not make architectural decisions that conflict with the approved specifications.
- Present alternatives and explain technical trade-offs when a decision is needed.
- Wait for user approval before implementing changes that affect story, gameplay, or architecture.

### Work Procedure
For non-trivial tasks:

1. Inspect the relevant source code and documentation.
2. Explain the current implementation.
3. Identify the problem or requirement.
4. Propose an implementation plan.
5. Wait for approval.
6. Implement only the approved plan.
7. Build and test the changes.
8. Report modified files, test results, and remaining issues.

Do not start implementation merely because a requirement can be inferred.

### User Instruction Priority

The user's latest explicit instruction takes precedence over
previously approved story, gameplay, and design decisions.

Previously established requirements are not immutable.
The user may revise, replace, or remove them at any time.

When the user explicitly requests a change:
1. Identify affected story, gameplay, and code elements.
2. Explain potential inconsistencies or side effects.
3. Ask for clarification only when necessary.
4. Implement the latest approved decision.

Do not reject a user-requested creative change merely because
it conflicts with existing project documentation.

However, changes affecting shared APIs or another member's
module must still follow the coordination rules.

## 4. Story and Narrative

### Main Characters
- Victim: 김재윤
- Business partner: 강민호
- Old friend: 최형우
- Actual culprit: 김성윤
- 김성윤 is the security team leader at 한결데이터.

### Background
The incident concerns the leakage of 120,000 customer records and the company's attempt to conceal the breach.

### Narrative Rules
- File modification time (mtime) and timestamps written inside file contents may intentionally disagree.
- This discrepancy can serve as an important forensic clue.
- Guardian protects evidence and controls access; it does not identify the culprit.
- The player must investigate and interpret evidence independently.

`docs/story.md` is the authoritative story and gameplay design document.
It covers characters, motives, the timeline, the 7-step deduction, evidence,
the house, A's investigation rules, the final note, suspect selection, and endings.

- Read it before implementing any narrative or gameplay feature.
- Items marked [미정] or [제안] in story.md are not decided. Ask the user. (Since T1, the earlier "사용자 검토 대기" design items are part of the official baseline. Remaining open items are in interfaces.md §15.)
- Never change story, characters, timeline, evidence, or gameplay rules without user approval.
- The 2026-11-02 meeting notes (not in the repository) are an early draft. They rank below story.md.

## 5. System Architecture

### Process and Thread Structure
- The Game Process and Guardian Process are separate processes.
- Guardian creates its Monitor Thread (the Guardian Monitor Thread, C) using pthread, inside the Guardian Process.
- The Guardian Monitor Thread monitors filesystem changes using inotify (C-13 to C-19).
- The Guardian Monitor Thread sends detected events to the Guardian IPC Handler through an internal pipe.
- The Guardian Monitor Thread must never write directly to the Game Process socket.
- A owns A-22 to A-26: the **Game Monitor Thread** in the Game Process (T2, 2026-11-19; not transferred to C).
  - A-23: it receives Guardian's results and replies through `guardian_poll_event()`.
  - A-24: it shares state with the main thread under a mutex and condition variable.
  - A-25, A-26: stop request, then `pthread_join()`.
  - It never calls curses, Shell, or Evidence functions.
  - While it runs, it is the only caller of `guardian_*`, except `guardian_start()` and `guardian_stop()` (interfaces.md §10.7).
- `fork()` (inside `guardian_start()`) happens before any thread exists. The Game Monitor Thread is created afterwards, with signals blocked.

### Evidence System

Required evidence:

| Evidence ID | Description |
|---|---|
| E-01 | Guardian access/deletion attempt log |
| E-02 | Audit report modification record |
| E-03 | Front door smart lock log |

Rules:
- Opening or reading a file does not automatically register it as evidence.
- Evidence must be explicitly registered after inspection and validation, through the Shell registration command. Any file may be tried. A non-evidence file prints "다른 증거를 등록해 주세요." with no penalty.
- B records an ID locally only after Guardian accepted it (interfaces.md §9). If the local record fails after acceptance, the same command can be retried, and Guardian does not count the ID twice. A Guardian communication failure makes Guardian unavailable for the session.
- The required list is `src/evidence/evidence_policy.h` (owned by B, included by C).
- Guardian approves Evidence access only when all three required evidence IDs have been registered.
- Guardian does not determine or announce the culprit.
- E-01 is B's story data (the Guardian log from 2026-11-13). C's runtime Guardian log is never evidence and is not visible in the Shell.

### Guardian
Guardian controls access to protected evidence and monitors relevant filesystem activity.

### Shell
Evidence access is disabled at process start. It persists across `shell_run()` calls
and changes only when A calls `shell_set_evidence_access()`.
A fatal Guardian condition revokes it for the rest of the session.
`ps`, `kill`, `accuse`, and any unlock command are not Shell commands.

The following commands must respect the Evidence access setting:
- ls
- cd
- cat
- stat
- the registration command

The Game Process must enable or disable Evidence access through the approved Shell API.

## 6. Interface Specification

`docs/interfaces.md` is the authoritative interface specification.

The current version is v3.0 r3 with the T2 amendment. The user adopted it as the official development baseline on 2026-11-19 (T1), with no separate team approval step. It replaces v2.0. `docs/development.md` is the matching development and test baseline.
Section 2 of interfaces.md is the only place where headers, structures, enums, and constants are defined.

Read it before implementing or integrating Guardian, Evidence, or Shell functionality.

### Guardian API
- guardian_start()
- guardian_submit_evidence()
- guardian_request_unlock()
- guardian_request_log()
- guardian_poll_event()
- guardian_stop()

Important:
- A return value of 0 from `guardian_submit_evidence()` means the message was successfully sent.
- A return value of 0 from `guardian_request_unlock()` also means the message was successfully sent.
- Neither return value means the operation was approved.
- Actual processing results must be received asynchronously through `guardian_poll_event()`.

### Evidence API
- evidence_init(), evidence_cleanup(): called by A
- evidence_register(): called only by B's Shell, after Guardian accepted the ID
- evidence_is_registered(), evidence_is_complete(): A and the Shell

`evidence_register()`:
- 1: Newly registered
- 0: Already registered
- -1: Error

### Filesystem API
- filesystem_prepare_case(): A calls it once, before `guardian_start()`. It sets story mtimes. The Shell shows times in KST (epoch + 9 h, then `gmtime_r`), never by changing TZ.

### Shell API
- shell_run(case_directory, hooks): returns `enum ShellExit` (ERROR, NORMAL, NOTE_CLOSED, QUIT)
- shell_set_evidence_access(): A is the only caller
- ShellHooks (`submit_evidence`, `request_unlock`, `quit_requested`): implemented by A and called by the Shell. `submit_evidence` and `request_unlock` return `enum ShellHookResult` and write a message into the Shell's buffer (interfaces.md §6.6). `quit_requested` returns nonzero to quit. A must not draw on screen inside hooks. B prints the message. A keeps at most one Guardian request outstanding and queues other events (§10).
- Evidence unlock is **automatic** (decided 2026-11-19). The Shell calls `request_unlock` once, right after the local commit of the third Guardian-accepted ID makes `evidence_is_complete()` become 1. There is no unlock command. Access opens only after Guardian's `UNLOCK_RESULT` approval (interfaces.md §6.4).

Evidence access must remain disabled by default.

### A Game Decisions (2026-11-19)
- A-09 `INVESTIGATION` is the investigation-notebook (evidence list, A-13) screen state, not the house investigation-message state.
- A-13 is opened from `HOME` with a shortcut key. The key and the way the screen closes are undecided; do not choose them without the user. There is no Shell command for it.
- The C-32 runtime Guardian log query stays, but only for development and demonstration. It is not a player-facing feature. The access method is chosen at implementation; do not add game features or interfaces for it.
- A-internal constants: `GAME_GUARDIAN_REPLY_TIMEOUT_MS` = 3000, `GAME_EVENT_QUEUE_CAP` = 32.

### IPC
- `ipc.h` / `GuardianMessage` are private to C. A and B must not include `ipc.h`.
- Communication uses SOCK_SEQPACKET.
- Validate received message size against sizeof(GuardianMessage).
- Reject truncated messages using MSG_TRUNC.
- Follow the message definitions and ownership rules in interfaces.md.

### Monitor Threads
- Guardian Monitor Thread (C, Guardian Process): sends monitoring events through an internal pipe. The Guardian IPC Handler forwards them to the Game Process.
- Game Monitor Thread (A, Game Process, A-22 to A-26): receives them with `guardian_poll_event()` and hands them to the main thread.
- Do not bypass this architecture.

Do not independently redefine any API or IPC message format.

## 7. Known Integration Issues

Headers in the repository predate v3.0. After the user approves v3.0, each owner rewrites their own headers exactly as in interfaces.md §2.
These are known issues, not permission to modify files outside A's responsibility.

| File | Difference from interfaces.md v3.0 §2 | Owner |
|---|---|---|
| src/shell/shell.h | Missing `ShellExit`, `ShellHookResult`, `ShellHooks`, the 2-argument `shell_run`, `shell_set_evidence_access` | B |
| src/evidence/evidence.h | Missing `evidence_is_registered`, `#include "evidence_policy.h"` | B |
| src/evidence/evidence_policy.h | Does not exist | B |
| src/filesystem/filesystem.h | Does not exist | B |
| src/guardian/guardian.h | Missing `evidence_id` field, REGISTER_RESULT and LOG events, named enums, `guardian_request_log` | C |
| src/guardian/ipc.h | Pre-v2.0 numbering (`MSG_REGISTER_EVIDENCE = 2`, …); missing `value` field and MSG 10–12. Must be replaced. | C |

Additional status (2026-11-19):
- Makefile builds main.c, game.c, and shell.c. game.c/game.h and the Makefile change are uncommitted A work.
- main.c/game.c do not yet integrate the Filesystem, Evidence, or Guardian APIs.
- src/shell/shell.c formats `stat` times with `localtime_r()` (host TZ). v3.0 requires KST (B).

When integration requires these changes, report the issue and coordinate with the responsible member.

Do not silently patch B/C files.

## 8. Git Workflow

### Branches
- main: Stable integrated branch
- feat/game-integration: A
- feat/shell-evidence: B
- feat/guardian: C

### Rules
- Never commit directly to main.
- Use the assigned feature branch.
- Pull or inspect the latest relevant changes before integration.
- Use Pull Requests for merging into main.
- PR review is required before merging.

### Commit Prefixes
Use one of the following prefixes:

- feat: New functionality
- fix: Bug fix
- refactor: Code restructuring
- docs: Documentation
- test: Tests
- chore: Maintenance

### Git Permissions
- Do not commit unless explicitly requested.
- Do not push unless explicitly requested.
- Do not merge branches or create PRs without authorization.
- Never overwrite or discard the user's uncommitted changes.

## 9. Coding and Testing Rules

- Follow the existing code style and architecture.
- Prefer small, focused changes.
- Avoid unnecessary refactoring.
- Do not introduce new dependencies without approval.
- Check memory allocation and resource cleanup.
- Handle file and IPC errors explicitly.
- Keep process and thread resource ownership consistent with interfaces.md.
- Do not claim a feature is complete unless it has been tested.
- Distinguish between implemented, compiled, and functionally tested features.

### Before Reporting Completion
Report:
1. What changed
2. Which files changed
3. Build result
4. Tests performed
5. Tests not performed
6. Remaining issues

Never report untested functionality as verified.

## 10. Documentation Priority

When information conflicts, use this priority:

1. Explicit decisions approved by the user
2. `docs/story.md` for story and gameplay rules
3. `docs/interfaces.md` for module contracts (headers, functions, IPC, ownership)
4. `docs/development.md` for work items, order, and tests
5. Existing source code
6. The 2026-11-02 meeting notes (early draft, outside the repository)
7. Claude's assumptions

If interfaces.md contradicts a story or gameplay rule in story.md, report it.
The interface must then be corrected, not the story.

Document roles:
- `docs/story.md`: story and gameplay rules
- `docs/interfaces.md`: functions, structures, IPC, inter-module contracts
- `docs/development.md`: development order, team work items, test plan
- `CLAUDE.md`: rules AI agents must follow and document priority
- `docs/architecture.md`: referenced but not yet written

Do not resolve conflicts by silently choosing an interpretation.

Ask the user when clarification is required.
