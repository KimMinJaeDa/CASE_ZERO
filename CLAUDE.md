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

Detailed story and timeline documentation is intended to be maintained in `docs/story.md`.

IMPORTANT:
`docs/story.md` does not currently exist.
Do not invent a replacement timeline or create this document without user approval.

Use only approved story information when implementing narrative-related features.

## 5. System Architecture

### Process and Thread Structure
- The Game Process and Guardian Process are separate processes.
- Guardian creates its Monitor Thread using pthread.
- The Monitor Thread monitors filesystem changes using inotify.
- The Monitor Thread sends detected events to the Guardian IPC Handler through an internal pipe.
- The Monitor Thread must never write directly to the Game Process socket.
- `fork()` must happen before the Game Process creates other threads.

### Evidence System

Required evidence:

| Evidence ID | Description |
|---|---|
| E-01 | Guardian access/deletion attempt log |
| E-02 | Audit report modification record |
| E-03 | Front door smart lock log |

Rules:
- Opening or reading a file does not automatically register it as evidence.
- Evidence must be explicitly registered after inspection and validation.
- Guardian approves Evidence access only when all three required evidence IDs have been registered.
- Guardian does not determine or announce the culprit.

### Guardian
Guardian controls access to protected evidence and monitors relevant filesystem activity.

### Shell
Evidence access is disabled by default.

The following commands must respect the Evidence access setting:
- ls
- cd
- cat
- stat

The Game Process must enable or disable Evidence access through the approved Shell API.

## 6. Interface Specification

`docs/interfaces.md` is the authoritative interface specification.

The current approved version is v2.0.

Read it before implementing or integrating Guardian, Evidence, or Shell functionality.

### Guardian API
- guardian_start()
- guardian_submit_evidence()
- guardian_request_unlock()
- guardian_poll_event()
- guardian_stop()

Important:
- A return value of 0 from `guardian_submit_evidence()` means the message was successfully sent.
- A return value of 0 from `guardian_request_unlock()` also means the message was successfully sent.
- Neither return value means the operation was approved.
- Actual processing results must be received asynchronously through `guardian_poll_event()`.

### Evidence API
- evidence_init()
- evidence_register()
- evidence_is_complete()
- evidence_cleanup()

`evidence_register()`:
- 1: Newly registered
- 0: Already registered
- -1: Error

### Shell API
- shell_run()
- shell_set_evidence_access()

Evidence access must remain disabled by default.

### IPC
- Communication uses SOCK_SEQPACKET.
- Validate received message size against sizeof(GuardianMessage).
- Reject truncated messages using MSG_TRUNC.
- Follow the message definitions and ownership rules in interfaces.md.

### Monitor Thread
- Sends monitoring events through an internal pipe.
- The Guardian IPC Handler forwards events to the Game Process.
- Do not bypass this architecture.

Do not independently redefine any API or IPC message format.

## 7. Known Integration Issues

The following discrepancies were identified during repository inspection.

They are known issues, not permission to modify files outside A's responsibility.

| File | Known discrepancy | Owner |
|---|---|---|
| src/shell/shell.h | Missing shell_set_evidence_access() declaration | B |
| src/guardian/guardian.h | Missing GUARDIAN_EVENT_REGISTER_RESULT | C |
| src/guardian/ipc.h | Missing value field and message definitions from v2.0 | C |

Additional status:
- Makefile currently builds main.c and shell.c only.
- main.c does not yet integrate Evidence or Guardian APIs.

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
2. `docs/interfaces.md` for module interfaces and system integration
3. Approved project documentation
4. Existing source code
5. Claude's assumptions

Do not resolve conflicts by silently choosing an interpretation.

Ask the user when clarification is required.
