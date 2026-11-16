# CASE ZERO — Development Guide

**Course:** ELEC462 System Programming  
**Team:** 13  
**Members:** 김민재(A), 김도연(B), 이은호(C)  
**Environment:** Ubuntu 24.04 / WSL2  
**Language:** C  
**Build:** GCC + Makefile  
**UI:** ncursesw

> 이 문서는 CASE ZERO의 전체 개발 방향, 시스템 구조, 팀원별 책임 및 협업 규칙을 정의하는 공통 개발 명세서다. 모든 팀원과 AI 에이전트는 이 문서를 기준으로 개발한다.

---

## 1. Project Overview

### 1.1 Concept

CASE ZERO는 Linux 터미널 기반 디지털 포렌식 추리 게임이다.

플레이어는 피해자의 집을 탐색하고 컴퓨터에 접근하여 자체 구현한 Linux 유사 Shell을 사용한다.

이메일, 메신저, 문서, 시스템 로그 등을 조사하여 디지털 증거를 수집하고 사건의 타임라인을 재구성한다.

최종적으로 Guardian이라는 보안 시스템의 인증을 통과하여 보호된 Evidence에 접근하고 사건의 진실을 밝혀야 한다.

### 1.2 Core Features

1. ncurses 기반 하우스 탐색 시스템
2. 자체 구현 Linux 유사 Shell
3. 파일 시스템 및 메타데이터 분석
4. 디지털 증거 수집 및 검증
5. 사건 타임라인 구성
6. Guardian 별도 프로세스
7. IPC 기반 프로세스 간 통신
8. pthread 기반 파일 모니터링
9. inotify 기반 파일 변경 감지
10. Guardian 인증 및 Evidence 접근 제어

### 1.3 Development Constraints

- C 언어만 사용한다.
- Ubuntu 24.04 환경에서 실행 가능해야 한다.
- GCC와 Makefile을 사용한다.
- ncursesw를 사용하여 터미널 UI를 구현한다.
- POSIX/Linux 시스템 프로그래밍 기능을 실제 기능에 활용한다.
- 외부 스크립트 언어로 핵심 기능을 구현하지 않는다.
- 기존 프로토타입의 기능을 보존하면서 확장한다.

---

## 2. Team Responsibilities

### A — 김민재: Game System & Integration

담당 디렉터리:
- `src/game/`
- 프로젝트 루트 `Makefile`
- `README.md`
- `docs/`

주요 책임:
- ncurses 게임 화면
- 플레이어 이동 및 상호작용
- 하우스 탐색 시스템
- 게임 상태 관리
- Shell 진입 및 복귀
- Evidence API 호출
- Guardian API 호출
- Guardian 이벤트에 따른 게임 상태 변경
- 전체 프로그램 통합 및 빌드 관리

A는 B와 C의 내부 구현을 직접 수정하지 않고 공개 API를 통해 기능을 호출한다.

### B — 김도연: Filesystem, Shell & Evidence

담당 디렉터리:
- `src/shell/`
- `src/filesystem/`
- `src/evidence/`
- `src/timeline/`
- `data/case01/`

주요 책임:
- 기존 Shell 유지 및 확장
- 파일 시스템 접근 및 샌드박스
- 파일 메타데이터 분석
- 조사 파일 열람
- 증거 검증 및 등록
- 사건 타임라인 구성
- 조사 자료 작성 및 관리

B는 게임 UI와 Guardian 내부 프로세스 구현을 담당하지 않는다.

### C — 이은호: Guardian & System Programming

담당 디렉터리:
- `src/guardian/`

주요 책임:
- Guardian 별도 프로세스 생성 및 종료
- `fork()` 및 `waitpid()` 활용
- `socketpair()` 기반 IPC
- `pthread_create()` 기반 모니터링 스레드
- `inotify` 기반 파일 변경 감지
- Guardian 로그
- 증거 인증 요청 처리
- 인증 결과 반환
- 비정상 접근 기록

C는 게임 UI와 증거 내용 분석을 담당하지 않는다.

---

## 3. Project Directory Structure

```text
CASE_ZERO/
├── src/
│   ├── game/                 # A
│   │   ├── main.c
│   │   ├── game.c
│   │   ├── game.h
│   │   ├── player.c
│   │   ├── player.h
│   │   ├── interaction.c
│   │   ├── interaction.h
│   │   ├── game_state.c
│   │   ├── game_state.h
│   │   └── ui.c
│   │
│   ├── shell/                # B
│   │   ├── shell.c
│   │   └── shell.h
│   │
│   ├── filesystem/           # B
│   │   ├── filesystem.c
│   │   └── filesystem.h
│   │
│   ├── evidence/             # B
│   │   ├── evidence.c
│   │   └── evidence.h
│   │
│   ├── timeline/             # B
│   │   ├── timeline.c
│   │   └── timeline.h
│   │
│   └── guardian/             # C
│       ├── guardian.c
│       ├── guardian.h
│       ├── ipc.c
│       ├── ipc.h
│       ├── monitor.c
│       ├── monitor.h
│       ├── guardian_log.c
│       └── guardian_log.h
│
├── data/
│   └── case01/
│       ├── Documents/
│       ├── Messenger/
│       ├── Logs/
│       └── Evidence/
│
├── tests/
├── docs/
│   ├── development.md
│   ├── interfaces.md
│   ├── architecture.md
│   └── story.md
│
├── Makefile
├── README.md
└── .gitignore
```

각 디렉터리의 담당자는 해당 영역의 파일과 구현을 관리한다.

공통 헤더 및 API 변경은 관련 담당자와 함께 관리한다.

---

## 4. System Architecture

### 4.1 Overall Architecture

CASE ZERO는 Game Process와 Guardian Process로 구성한다.

```text
                  GAME PROCESS
        ┌────────────────────────────┐
        │          Game              │
        │             A              │
        │                            │
        │  House / UI / Game State   │
        │             │              │
        │             ▼              │
        │          Shell             │
        │             B              │
        │                            │
        │    Evidence / Timeline     │
        │             B              │
        └─────────────┬──────────────┘
                      │
                 socketpair()
                      │
                      ▼
               GUARDIAN PROCESS
        ┌────────────────────────────┐
        │          Guardian          │
        │              C             │
        │                            │
        │     IPC Command Handler    │
        │              │             │
        │              ▼             │
        │       Monitor Thread       │
        │          pthread           │
        │              │             │
        │              ▼             │
        │           inotify          │
        │              │             │
        │              ▼             │
        │        Guardian Log        │
        └────────────────────────────┘
```

### 4.2 Process and Thread Design

**확정 구조: 별도 Guardian Process 내부에 Monitor Thread를 생성한다.**

동작 순서:

1. 게임이 시작된다.
2. A가 `guardian_start()`를 호출한다.
3. C가 `socketpair()`로 IPC 통신 채널을 만든다.
4. C가 `fork()`를 실행해 Guardian Process를 생성한다.
5. 부모 프로세스는 게임을 계속 실행한다.
6. 자식 프로세스는 Guardian 역할을 수행한다.
7. Guardian Process 내부에서 `pthread_create()`를 호출한다.
8. Monitor Thread가 `inotify`를 이용해 감시 대상 파일을 관찰한다.
9. 변경 이벤트를 처리하고 로그에 기록한다.
10. Guardian은 게임에서 전달한 인증 요청을 처리한다.

책임 구분:

- Guardian Process 생성: C
- Guardian 내부 Monitor Thread 생성 및 종료: C
- IPC 송수신: C
- Guardian API 호출 및 이벤트 처리: A
- 증거 내용 검증: B

A는 모니터링 스레드를 직접 생성하지 않는다.

`fork()`는 게임 프로세스에서 다른 스레드가 생성되기 전에 수행하는 것을 원칙으로 한다.

### 4.3 Guardian Access Control

Guardian은 게임 내 Evidence 접근을 위한 인증 시스템이다.

Guardian이 승인했다고 해서 Linux 파일 시스템의 실제 권한이 자동으로 변경되는 것은 아니다.

게임은 Guardian의 승인 응답을 확인한 후 자체 Shell의 접근 제어 로직에서 Evidence 접근을 허용한다.

---

## 5. Evidence System

### 5.1 Required Evidence

초기 필수 증거는 다음 세 가지다.

| ID | Evidence | 의미 |
|---|---|---|
| E-01 | Guardian 접근 로그 | 증거 삭제 또는 무단 접근 시도 |
| E-02 | 감사 보고서 변경 기록 | 사건 관련 보고서 조작 |
| E-03 | 현관 스마트 도어락 로그 | 사건 당일 추가 방문자의 출입 |

세 증거는 사건 스토리와 타임라인에 맞춰 구성한다.

### 5.2 Evidence Registration

단순히 파일을 열었다고 증거가 자동 등록되어서는 안 된다.

플레이어가 파일을 조사하고 필요한 사실을 확인한 뒤 증거로 등록하는 과정을 거친다.

역할 구분:

- B: 증거의 유효성 검증 및 등록
- A: 증거 등록 UI와 게임 흐름 연결
- C: 전달받은 증거 ID의 인증 조건 확인

### 5.3 Guardian Authentication

Guardian은 다음 세 ID를 모두 받아야 한다.

```text
E-01
E-02
E-03
```

중복 ID는 하나로 취급한다.

세 증거가 모두 등록되지 않았다면 인증을 거부한다.

Guardian은 범인을 판정하지 않는다. Evidence 접근 승인 여부만 판단한다.

---

## 6. Story Consistency

### 6.1 Main Characters

| 인물 | 역할 |
|---|---|
| 김재윤 | 피해자, 프리랜서 보안 개발자 |
| 강민호 | 사업 파트너 |
| 최형우 | 피해자의 오랜 친구 |
| 김성윤 | 한결데이터 보안팀장, 실제 범인 |

### 6.2 Incident Background

- 한결데이터에서 고객 정보 12만 건이 유출되었다.
- 김성윤은 회사의 정보 은폐와 관련되어 있다.
- 김재윤은 보안 감사 과정에서 문제를 발견했다.
- 김성윤은 보고서의 관련 내용을 삭제하도록 압박했다.
- 김재윤은 이를 거부하고 관련 자료를 Guardian으로 보호했다.
- 김성윤은 강민호의 계정을 이용하고 회사 출입 기록을 조작하여 범행을 은폐하려 한다.

### 6.3 Timeline Consistency

모든 문서, 메신저, 이메일, 시스템 로그의 시각은 동일한 사건 타임라인을 기준으로 한다.

다음 사실 사이에 모순이 발생하지 않도록 한다.

- 최형우의 방문 및 퇴장
- 김재윤이 최형우에게 보낸 메시지
- 강민호의 비행기 탑승
- 김성윤의 주택 출입
- 강민호 계정으로 이루어진 로그인
- 보고서 및 출입 기록의 수정 시각
- Guardian 접근 로그

파일의 mtime과 파일 내부에 기록된 사건 시각이 불일치하는 경우 그 불일치 자체가 조사 단서가 될 수 있다.

상세 사건 타임라인은 `docs/story.md`를 기준으로 관리한다.

---

## 7. Development Rules

### 7.1 General Rules

1. 담당자는 자신의 모듈을 중심으로 개발한다.
2. 다른 담당자의 내부 구현을 임의로 수정하지 않는다.
3. 모듈 간 통신은 공개 API를 통해 수행한다.
4. API 변경 시 관련 담당자에게 즉시 공유한다.
5. 기존 기능을 제거하기 전에 영향 범위를 확인한다.
6. 오류 처리를 생략하지 않는다.
7. 동적 메모리, 파일 디스크립터, 스레드, 프로세스 자원을 적절히 해제한다.
8. 코드 변경 후 컴파일과 테스트를 수행한다.
9. 실제로 테스트하지 않은 기능을 구현 완료라고 보고하지 않는다.

### 7.2 AI Agent Rules

모든 AI 에이전트는 다음을 준수한다.

- 작업 전에 현재 저장소 구조를 확인한다.
- 기존 소스 코드를 읽고 현재 구현 상태를 파악한다.
- 본 문서와 `interfaces.md`를 기준으로 작업한다.
- 담당하지 않는 파일을 임의로 생성하거나 수정하지 않는다.
- 다른 모듈의 API를 임의로 변경하지 않는다.
- 필요한 API가 없다면 임의로 대체 구현하지 않고 담당자에게 요청한다.
- 새 라이브러리나 외부 의존성을 추가하기 전에 팀에 알린다.
- 변경한 파일, 기능, 테스트 결과, 남은 문제를 보고한다.

---

## 8. GitHub Collaboration

Repository:

`https://github.com/KimMinJaeDa/CASE_ZERO`

### 8.1 Branch Strategy

The `main` branch is the stable, integrated version of the project.

Each member develops features in a separate branch.

- `main`: Stable integrated version
- `feat/game-integration`: A (김민재)
- `feat/shell-evidence`: B (김도연)
- `feat/guardian`: C (이은호)

Each member should primarily work in their assigned branch.

### 8.2 Development Workflow

Follow this workflow when starting and completing a task.

1. Switch to `main` and pull the latest changes.
2. Switch to your assigned feature branch or create it if it does not exist.
3. Implement and test your assigned functionality.
4. Commit changes frequently using meaningful commit messages.
5. Push your feature branch to GitHub.
6. Create a Pull Request targeting `main`.
7. Request a review from another team member.
8. Merge only after reviewing and testing the changes.
9. Update your local `main` after the merge.

Example: Creating a feature branch for the first time.

```bash
git switch main
git pull origin main
git switch -c feat/guardian
```

Example: Pushing changes.

```bash
git add .
git commit -m "feat: implement Guardian process"
git push -u origin feat/guardian
```

For existing branches, use `git switch <branch-name>` instead of creating the branch again.

Direct commits to `main` are not allowed.

### 8.3 Commit Convention

Use the following prefixes for commit messages.

- `feat`: New functionality
- `fix`: Bug fix
- `refactor`: Code restructuring
- `docs`: Documentation changes
- `test`: Test additions or modifications
- `chore`: Build configuration or project maintenance

Examples:

```text
feat: implement Guardian process
fix: correct IPC message handling
refactor: separate filesystem module
docs: update architecture specification
test: add evidence validation tests
chore: update Makefile
```

### 8.4 Collaboration Rules

- Each member should primarily modify their assigned modules.
- Coordinate interface changes before implementation.
- Do not modify shared header declarations without discussing them with the relevant members.
- Keep commits small and focused.
- Test the integrated program after merging.
- Report completed work, test results, and remaining issues.
- Resolve merge conflicts with the relevant module owner.

---

## 9. Build and Test

### 9.1 Environment

Ubuntu 24.04

필요 패키지:

```bash
sudo apt update
sudo apt install build-essential libncurses-dev pkg-config
```

### 9.2 Build

프로젝트 루트에서 실행한다.

```bash
make
```

실행 파일:

```text
case01
```

정리:

```bash
make clean
```

### 9.3 Module Tests

| 담당자 | 주요 테스트 |
|---|---|
| A | 게임 이동, 상호작용, 화면 전환, 전체 실행 |
| B | Shell 명령, 샌드박스, 메타데이터, 증거 검증 |
| C | Guardian 시작/종료, IPC, 인증, 파일 감시 |

### 9.4 Integration Tests

- Guardian 실행 및 정상 종료
- IPC 통신
- 증거 3개 등록
- 증거 부족 시 인증 거부
- 증거 충족 시 인증 승인
- Evidence 접근 제어
- 파일 변경 이벤트 감지
- Guardian 로그 기록
- 전체 게임 실행 및 종료

---

## 10. Development Phases

### Phase 1 — Interface and Structure

- 공통 API 확인
- 디렉터리 구조 확인
- IPC 메시지 구조 확인
- 헤더 파일 작성
- 공통 개발 규칙 적용

### Phase 2 — Independent Development

- A: 게임 시스템 및 UI
- B: Shell, Filesystem, Evidence
- C: Guardian, IPC, Monitor

각 담당자는 자신의 모듈을 개별 테스트한다.

### Phase 3 — Intermediate Integration

- A ↔ B: Shell 연결
- A ↔ B: Evidence 등록 연결
- A ↔ C: Guardian 연결
- B ↔ C: Evidence ID 규칙 연결

### Phase 4 — Full Integration

- Guardian 인증
- 파일 모니터링
- Evidence 접근 제어
- 게임 상태 연결
- 스토리 및 타임라인 검증

### Phase 5 — Final Testing

- 전체 빌드
- 예외 상황 테스트
- 자원 해제 확인
- README 및 개발 문서 정리
- 최종 시연 준비

---

## 11. Reference Documents

- `docs/development.md`: 전체 개발 방향 및 역할 분담
- `docs/interfaces.md`: 공개 API, IPC 및 데이터 전달 규칙
- `docs/architecture.md`: 시스템 아키텍처 상세 설계
- `docs/story.md`: 사건 배경 및 타임라인

모든 개발자는 관련 문서를 함께 참조한다.

**CASE ZERO는 세 개의 독립 모듈을 하나의 프로그램으로 통합하는 팀 프로젝트다. 각 담당자는 자신의 모듈을 구현하는 동시에 전체 시스템에서 해당 모듈이 맡는 역할을 이해해야 한다.**