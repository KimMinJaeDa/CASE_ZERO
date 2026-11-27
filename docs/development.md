# CASE ZERO — Development Guide

**Course:** ELEC462 System Programming  
**Team:** 13  
**Members:** 김민재(A), 김도연(B), 이은호(C)  
**Environment:** Ubuntu 24.04 / WSL2  
**Language:** C  
**Build:** GCC + Makefile  
**UI:** ncursesw

**Last updated:** 2026-11-19 (aligned with `docs/story.md` and `docs/interfaces.md` v3.0 r3, the official development baseline (T1), with the T2 amendment)

> 이 문서는 팀별 작업 항목, 기능 ID, 선행 조건, 통합 순서, 테스트 계획을 정의한다.
>
> - 스토리·게임플레이 규칙: `docs/story.md`
> - 함수·구조체·IPC·모듈 간 계약: `docs/interfaces.md` (이 문서는 API를 다시 정의하지 않고 해당 절을 참조한다)
> - 이 문서가 위 두 문서와 충돌하면 위 문서가 우선한다.

---

## 0. 변경 이력

| 날짜 | 내용 |
|---|---|
| 2026-11 | 최초 작성 |
| 2026-11-19 | story.md 확정본과 interfaces.md v3.0에 맞춰 정리했다. |
| 2026-11-19 (r2) | 2026-11-02 회의록 원본과 기능 ID를 대조했다. Guardian 우선 등록 모델, 훅·이벤트 큐, 해제 트리거 비교(r3에서 자동 해제로 결정), 오류 분류, KST 처리를 반영했다. 근거 없는 ID 번호(C-35~C-39)의 확정 표기를 철회했다. (팀 검토 대기) |
| 2026-11-19 (r3) | 사용자 결정 반영: Evidence 자동 해제 확정(명시적 해제 명령 폐기). A-09 `INVESTIGATION` = 수사 노트(증거 목록) 화면 상태. A-13은 HOME 단축키로 진입(키 미정). C-32 런타임 로그는 개발·시연용으로만 사용(접근 방식은 구현 단계에서 결정). A 응답 대기 타임아웃 3000ms, 이벤트 큐 32개. |
| 2026-11-19 (T1) | interfaces.md v3.0 r3와 이 문서를 공식 개발·테스트 기준으로 확정했다(사용자 결정, 별도 팀 승인 절차 없음). |
| 2026-11-19 (T2) | A-22~A-26(게임 측 감시 스레드)을 A 담당으로 유지한다. C 이관 내용을 철회하고, C의 Guardian 프로세스 내부 inotify 감시와 구분했다 (interfaces §0.5, §10.7). |
| 2026-11-19 | §4.5 House Map 추가 (100×35, 아래 행에서 100×30으로 개정): 100×35 화면, 5개 공간(작업실이 가장 깊은 곳), 출입구, 물건 24개(조사 가능 14, 배경 10) 좌표. Shell 진입 조건은 story.md §9.8에 기록했다. |
| 2026-11-19 | §4.5 개정 (Windows Terminal 실기 테스트 반영): 최소 터미널 100×30, 맵 1~24행, UI 25~29행(조사 안내 줄 삭제), 거실 축소(71×15 → 67×10), 물건 23개 모두 조사 가능, 한글 표시, 주방 식탁 제외. |
| 2026-11-19 | §4.5 수정 (실기 테스트 2차): 침대·컴퓨터 그림에 한글 이름 표시. 프린터 앞 통로가 1칸(x97)뿐이어서 서랍·컴퓨터·커피잔을 왼쪽으로 옮김(서랍 x65, 컴퓨터 x72, 커피잔 x87). 프린터 위치는 그대로. |

---

## 1. Project Overview

### 1.1 Concept

CASE ZERO는 Linux 터미널 기반 디지털 포렌식 추리 게임이다.

플레이어는 디지털 포렌식 수사관으로, 사건 다음 날(11월 14일) 피해자의 집을 탐색한다. 작업실 컴퓨터의 자체 구현 Linux 유사 Shell로 문서, 메신저, 이메일, 로그, 파일 메타데이터를 조사한다. E-01~E-03을 명시적으로 등록하고 Guardian의 승인을 받아 Evidence를 연다. 마지막으로 Evidence 메모를 읽고 범인을 지목한다.

### 1.2 Core Features

1. ncurses 기반 하우스 탐색 및 근접 상호작용 조사 시스템
2. 자체 구현 Linux 유사 Shell
3. 파일 시스템 및 메타데이터(mtime) 분석
4. 디지털 증거 등록 및 검증
5. 사건 타임라인 구성
6. Guardian 별도 프로세스 (`fork`)
7. IPC 기반 프로세스 간 통신 (`socketpair`, `SOCK_SEQPACKET`)
8. pthread 기반 감시: Guardian 프로세스 내부 inotify 감시(C)와, 그 결과를 받는 게임 측 감시 스레드(A, A-22~A-26)
9. inotify 기반 파일 변경 감지
10. Guardian 인증 및 Evidence 접근 제어
11. 범인 선택, 정답·오답 엔딩, 오답 재도전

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

책임 경계와 호출 방향의 기준은 `interfaces.md` §1이다. 이 절은 작업 관점의 요약이다.

### A — 김민재: Game System & Integration

담당: `src/game/`, 루트 `Makefile`, `README.md`, `docs/`

- 하우스 탐색, 근접 조사, 하단 메시지 (story.md §9)
- 게임 상태 머신 (§4.4), 범인 선택·판정·엔딩·재도전
- 수사 노트(A-13, 증거 목록) 화면: `INVESTIGATION` 상태. HOME에서 단축키로 진입한다(키 미정). Shell 명령으로는 진입하지 않는다.
- 런타임 Guardian 로그(C-32)의 개발·시연용 접근 경로. 플레이어용 기능이 아니며, 접근 방식은 구현 단계에서 정한다.
- `ShellHooks` 구현 (`submit_evidence`, `request_unlock`, `quit_requested`) (interfaces §10)
- Guardian 시작·종료, 응답 대기(3000ms), 이벤트 큐(32개), Guardian 가용성 상태 (interfaces §10, §11)
- 게임 측 감시 스레드(Game Monitor Thread, A-22~A-26): 생성(A-22), `guardian_poll_event()` 감시 루프(A-23), mutex·condvar 공유 데이터 보호(A-24), 종료 요청(A-25), `pthread_join`(A-26). 스레드가 실행되는 동안 `guardian_start`/`stop`을 제외한 모든 `guardian_*` 호출은 이 스레드가 한다 (interfaces §10.7).
- 게임 인증 상태 소유, `shell_set_evidence_access()`의 유일한 호출자
- 게임 프로세스 시그널 처리, ncurses, 빌드, 통합

A의 스레드는 게임 측 감시 스레드 하나뿐이다. 이 스레드는 curses, Shell, Evidence 함수를 호출하지 않는다. A는 `evidence_register()`를 호출하지 않고 `ipc.h`를 include하지 않는다.

### B — 김도연: Filesystem, Shell & Evidence

담당: `src/shell/`, `src/filesystem/`, `src/evidence/`, `src/timeline/`, `data/case01/`

- Shell 명령과 샌드박스. 시각 표시는 KST (interfaces §5)
- 사건 데이터 파일과 `filesystem_prepare_case()`
- 파일→증거 ID 판별, 로컬 증거 레지스트리, `evidence_policy.h`
- 등록 명령: Guardian이 수락한 뒤에만 로컬에 기록한다 (interfaces §9)
- 자동 해제 트리거: 세 번째 증거를 Guardian 승인 후 로컬에 기록해 `evidence_is_complete()`가 1이 되는 순간 `request_unlock`을 1회 호출한다 (interfaces §6.4, §9.2 5단계). 해제 명령은 없다.
- Evidence 접근 강제, 권한 회수 시 루트로 이동
- 최종 메모 뷰어, `SHELL_EXIT_NOTE_CLOSED` / `SHELL_EXIT_QUIT` 반환
- 타임라인 분석

B는 Guardian 함수를 호출하지 않는다. Guardian으로의 전달은 A의 `ShellHooks`를 통해서만 한다.

### C — 이은호: Guardian & System Programming

담당: `src/guardian/`

- Guardian 프로세스 생성·종료 (`fork`, `waitpid`, 종료 타임아웃 후 `SIGKILL`)
- IPC 채널과 메시지 검증 (`socketpair`, `SOCK_SEQPACKET`, `MSG_TRUNC`, `MSG_NOSIGNAL`)
- 자식 프로세스의 시그널 무시, 부모 종료(EOF) 시 자식 종료
- 권위 있는 Guardian 증거 저장소. `evidence_policy.h` 기준으로 검증하고 해제 정책을 실행한다
- Guardian 프로세스 내부 파일 감시: inotify(C-13~C-19), Guardian Monitor Thread, 내부 파이프. 게임 측 감시 스레드(A)와는 다른 스레드이며, 결과는 `MSG_FILE_CHANGED`로 게임에 전달된다.
- 런타임 Guardian 로그와 로그 조회

C는 게임 UI, Shell, 증거 내용 분석을 담당하지 않는다.

### 2.1 기능 ID — 회의록 원본 대조 결과

대조 원본: `2026-11-02 시프 1차 회의` 메모 (저장소 밖, A 보관 텍스트 파일). story.md §11은 이 메모의 ID 표를 옮긴 것이다.

**회의록에서 확인되는 ID 이동 (회의 당시 결정)**

| 회의록 근거 | 내용 |
|---|---|
| "A-4. 멀티스레드 감시 (C에서 이동)" / "스레드는 A … 로 옮겼어" | C의 감시 스레드 절이 A-22~A-26으로 이동 |
| "B-6. Guardian 해금 조건 (C에서 이동)" | C의 해금 조건 항목이 B-38로 이동 |
| "B-32 … (C-30 무결성 검증과 합침)" | C-30이 B-32에 병합 |
| C 표에 C-20~C-24, C-26, C-30이 없음 | 위 이동으로 빠진 번호로 보인다. 원래 번호와 이동 후 번호의 1:1 대응은 회의록에 명시되어 있지 않다. C-20~C-24는 A-22~A-26, C-26은 B-38에 대응하는 것으로 **추정**된다. |
| "시간 남으면 할 것": C-03, C-28, C-29, B-29, B-31 | 선택 구현 항목 |

**v3.0에서 바뀌는 항목**

| ID | 회의록·story.md | v3.0 | 상태 |
|---|---|---|---|
| A-22~A-26 | A가 게임 프로세스에서 감시 스레드 생성·루프·mutex·종료요청·join | **A 담당 유지 (T2).** 게임 측 감시 스레드. 감시 루프(A-23)가 호출하는 C 함수는 `guardian_poll_event()`다 (interfaces §10.7) | r1~r3의 C 이관은 T2로 철회. A-23 = `guardian_poll_event()` 기반 Guardian IPC 감시 루프로 확정 (2026-11-19) |
| A-21 | ncurses, 스레드, 프로세스 정리 | 회의록 그대로: ncurses 정리, 게임 측 감시 스레드 종료·join, `guardian_stop()`으로 Guardian 프로세스 정리 | T2로 원래 설명 복원 |
| C-3 설명 | "A의 감시 스레드가 호출할 수 있도록 함수 형태로" | C-13~C-19는 Guardian 프로세스 내부에서 동작한다. 그 결과는 IPC로 전달되고, A의 감시 스레드가 `guardian_poll_event()`로 받는다. | 설명 구체화 |
| B-38 / C-10 | 조건 목록을 C에게 전달 / B가 준 조건 목록 사용 | 전달 수단: `evidence_policy.h` | 구체화 |
| C-32 | 메인 게임에서 로그 확인 | `guardian_request_log()` / `MSG_LOG_*`. A의 개발·시연용 경로에서만 호출하며 플레이어에게는 노출하지 않는다. | 인터페이스 신설. 노출 범위는 r3에서 결정 |
| A-15 | 회의록: 수집한 증거와 선택 결과 비교 | story.md: 선택한 용의자가 김성윤인지 판정 | story.md가 이미 변경했으므로 story.md를 따른다 |

**감시 기능의 담당 구분 (T2, 2026-11-19)**

| 구분 | 담당 | 위치 | ID | 역할 |
|---|---|---|---|---|
| 파일시스템 감시 | C | Guardian 프로세스 | C-13~C-19 (+ Guardian Monitor Thread, 내부 파이프) | inotify로 `data/case01/Evidence/`의 생성·수정·삭제를 감지해 `MSG_FILE_CHANGED`로 보낸다 |
| 게임 측 감시 스레드 | A | 게임 프로세스 | A-22~A-26 | Guardian의 감시 결과와 요청 응답을 `guardian_poll_event()`로 받아 이벤트 큐와 응답 슬롯에 넣는다. 훅의 요청을 대신 전송한다 |

연결은 공개 API(`guardian_*`)만 사용한다. 함수 원형과 IPC는 바뀌지 않는다. ID 표기 문제(r2의 ①②③ 안)는 T2로 해소되었다: A-22~A-26을 그대로 쓰고 새 ID는 만들지 않는다.

**경계 정리**

| 겹쳐 보이는 항목 | 정리 |
|---|---|
| A-10 조사 진행도 / B-26 추리 진행도 | A-10은 집 물건 조사 여부와 게임 플래그(인증, 메모 닫힘). B-26은 증거 등록 진행도. A는 B의 상태를 복제하지 않는다. |
| A-13 조사 결과 화면 / B-24 증거 목록 | B-24는 저장·조회(`evidence_is_registered`), A-13은 표시(수사 노트, `INVESTIGATION` 상태, HOME 단축키로 진입) |
| A-12·A-20 표시 / C-33·C-34 전달 | C가 전달하고, A의 감시 스레드가 받고, A의 메인 스레드가 표시한다. Shell 실행 중에는 훅 반환 메시지를 B가 출력한다. |
| A-23 감시 루프 / C-15·C-16 이벤트 대기·수신 | C-15·C-16은 Guardian 프로세스 안에서 inotify fd를 `poll`/`read`한다. A-23은 게임 프로세스 안에서 `guardian_poll_event()`로 IPC 메시지를 받는다. 서로 다른 프로세스와 fd다. |
| B-36 Guardian 로그 데이터 / C-18 이벤트 기록 | B-36은 사건 당시 기록(E-01). C-18은 런타임 로그 (interfaces §4.7) |
| B-20 파일 접근 제한 / C-25 접근 정책 | B-20은 Shell 내 강제, C-25는 감시·보호 대상 디렉터리 정의. 허용 여부 변경은 A만 한다. |
| B-22·B-23 / C 증거 저장소 | B는 Guardian이 확인한 사본을 갖는다. 해제 판단은 C의 저장소가 기준이다 (interfaces §9). |

### 2.2 플레이어 명령어

| 명령 | ID |
|---|---|
| `ls`, `ls -a` | B-03, B-04 |
| `cd` | B-05 |
| `pwd` | B-06 |
| `cat` (최종 메모는 뷰어) | B-07 |
| `stat` (KST) | B-08, B-27 |
| `help`, `clear`, `exit` | B-09~B-11 |
| 증거 등록 명령 (이름은 B가 결정) | B-21~B-23 |

해제 요청 명령은 없다. Evidence 해제는 자동이다(§5). `ps`, `kill`, `accuse`는 제공하지 않는다. 회의록 초기 기획의 기록은 story.md §12와 부록 A에 있다.

---

## 3. Project Directory Structure

```text
CASE_ZERO/
├── src/
│   ├── game/                 # A
│   │   ├── main.c
│   │   ├── game.c / game.h   # 초기화·종료, 시그널, Shell 실행 래퍼 (구현됨, 미커밋)
│   │   ├── player.c/.h       # (예정)
│   │   ├── interaction.c/.h  # (예정)
│   │   ├── game_state.c/.h   # (예정)
│   │   └── ui.c              # (예정)
│   ├── shell/                # B: shell.c, shell.h
│   ├── filesystem/           # B: filesystem.c, filesystem.h
│   ├── evidence/             # B: evidence.c, evidence.h, evidence_policy.h (C도 include)
│   ├── timeline/             # B: timeline.c, timeline.h (B 내부)
│   └── guardian/             # C: guardian.c/.h, ipc.c/.h (ipc.h는 C 전용),
│                             #    monitor.c/.h, guardian_log.c/.h
├── data/case01/              # B: Documents/ Messenger/ Logs/ Evidence/
├── tests/
├── docs/                     # development.md, interfaces.md, story.md, architecture.md(미작성)
├── Makefile
├── README.md
└── .gitignore
```

---

## 4. System Architecture

### 4.1 Overall Architecture

```text
        GAME PROCESS (main thread + Game Monitor Thread, both A)
   ┌──────────────────────────────────────────────────────────┐
   │ A: House / UI / State / Accusation / event queue          │
   │    │ shell_run(dir, &hooks)            ▲ ShellHooks         │
   │    ▼                                   │ (submit, unlock,   │
   │ B: Shell ─ evidence_register ─▶ B: registry   quit)        │
   │    ▲ shell_set_evidence_access (A only)                     │
   │ A: Game Monitor Thread (A-22~A-26): guardian_* ─┐          │
   └──────────────────────────────────────────────────┼─────────┘
                                                      │ socketpair(SOCK_SEQPACKET)
                    GUARDIAN PROCESS (C)              ▼
   ┌──────────────────────────────────────────────────────────┐
   │ IPC handler ◀─ internal pipe ─ Guardian Monitor Thread     │
   │                                 (inotify, C-13~C-19)      │
   │ evidence store (policy: evidence_policy.h), runtime log    │
   └──────────────────────────────────────────────────────────┘
```

### 4.2 Process and Thread Design

- 게임 프로세스: 메인 스레드와 게임 측 감시 스레드(A-22~A-26, A 소유). 감시 스레드는 `guardian_start()`의 `fork()` 이후에 생성하므로 fork-before-threads 규칙을 지킨다.
- Guardian 프로세스: IPC 처리기와 Guardian Monitor Thread(C 소유, inotify).
- 두 감시 스레드는 서로 다른 프로세스에 있고, IPC로만 연결된다.
- 초기화·종료 순서는 interfaces §12, 스레드 규칙은 §10.7을 따른다.

### 4.3 Evidence Access

| 상황 | Evidence 접근 |
|---|---|
| 게임 시작, Shell 최초 진입 | 비활성 |
| 증거 미완료, 정상적인 거부 | 비활성 |
| 해제 승인 | 훅 안에서 즉시 활성 |
| Shell 재진입, 오답 재도전 | 유지 |
| Guardian 치명 오류(종료, 통신 단절, 타임아웃, 불일치) | 비활성, 이후 세션 동안 재활성 불가 |
| 게임 종료 | 비활성 |

상세 규칙: interfaces §6.2, §11.

### 4.4 Game State Machine (A)

| 상태 | 내용 | 나가기 |
|---|---|---|
| `BRIEFING` | 시작 시 한 번 표시하는 사건 브리핑(story.md §8.1 2단계). 게임 시간은 흐르지 않고 Guardian 이벤트는 폴링만 한다. | `Enter` → `HOME` |
| `HOME` | 집 탐색, 근접 조사, 하단 메시지(조사 메시지 표시도 `HOME`에 속함), 메모 화면, 큐에 쌓인 Guardian 이벤트 표시 | 컴퓨터에서 `E` → `SHELL`, 단축키(미정) → `INVESTIGATION`, `q` → 종료 |
| `INVESTIGATION` | 수사 노트(A-13): `EVIDENCE_REQUIRED`의 제목과 `evidence_is_registered()` 결과를 표시. Guardian 이벤트는 폴링만 한다. | 닫기(방법 미정) → `HOME` |
| `SHELL` | `shell_run()` 실행 중 | `NORMAL` → `HOME`, `NOTE_CLOSED` → `ACCUSATION`, `QUIT` → 종료, `ERROR` → `HOME` |
| `ACCUSATION` | 김성윤·강민호·최형우 선택 (Guardian 이벤트는 폴링만 하고 표시하지 않음, interfaces §10.5) | 선택 → `ENDING_*` |
| `ENDING_CLOSED` | CASE CLOSED, 진상 요약 | 종료 |
| `ENDING_UNRESOLVED` | CASE UNRESOLVED, `다시 추리하기` | `ACCUSATION` |

story.md A-09의 `INVESTIGATION`은 수사 노트(증거 목록) 화면 상태다. 집에서 조사 메시지가 표시되는 상태(`HOME`)와 구분한다. 진입 단축키와 닫기 방법은 미정이다(§11).

### 4.5 House Map (A)

집 탐색 맵의 확정 설계다 (2026-11-19 사용자 승인, 같은 날 Windows Terminal 실기 테스트를 반영해 100×30으로 개정). 공간 구성과 Shell 진입 조건 같은 게임 규칙은 story.md §7, §9.8을 따르며, 이 절은 좌표와 배치만 정한다. 구현은 `src/game/main.c`의 `house`, `rooms[]`, `doors[]`, `objects[]` 표이며, 벽 그리기와 충돌 판정은 같은 `is_wall()`을 사용한다.

**좌표와 화면**

- 좌표는 화면 절대 좌표다(x = 열, y = 행). 최소 터미널 크기는 **100×30**이며, 이보다 작으면 경고만 표시하고 입력을 무시한다.
- 0행 제목, 1~24행 맵, 25행 조작 안내, 26행 빈 줄, 27~28행 메시지, 29행 닫기 안내(`[SPACE / ENTER] 닫기`).
- 집 외벽은 x1~98, y1~24(98×24), 내부는 96×22다. 외벽 밖은 이동할 수 없다.
- 방은 벽을 공유한다. 출입구는 집 전체 목록으로 관리하므로 공유 벽의 틈은 양쪽 방 모두에서 열린다.
- 벽 문자: 어느 방이든 모서리인 칸은 `+`, 가로 벽은 `-`, 세로 벽은 `|`.
- 물건 그림은 한글이며, 물건의 너비는 터미널 표시 폭(한글 1글자 = 2칸)으로 정한다.

**방** (크기는 벽 포함)

| 방 | 위치 (x, y) | 크기 | 내부 | 이름 표시 |
|---|---|---|---|---|
| 주방 | (1, 1) | 30×17 | x2~29, y2~16 | `[ 주방 ]` (3,1) |
| 현관 | (1, 17) | 30×8 | x2~29, y18~23 | `[ 현관 ]` (20,24) |
| 침실 | (30, 1) | 35×13 | x31~63, y2~12 | `[ 침실 ]` (33,1) |
| 작업실 | (64, 1) | 35×13 | x65~97, y2~12 | `[ 작업실 ]` (67,1) |
| 거실 | (30, 13) | 69×12 | x31~97, y14~23 | `[ 거실 ]` (44,24) |

**출입구** (모든 방은 거실로 연결된다)

| 연결 | 위치 |
|---|---|
| 주방 ↔ 거실 | x=30, y14~16 (세로 3칸) |
| 현관 ↔ 거실 | x=30, y19~21 (세로 3칸) |
| 침실 ↔ 거실 | y=13, x45~48 (가로 4칸) |
| 작업실 ↔ 거실 | y=13, x88~91 (가로 4칸) |

- 플레이어 시작 위치: (13,22), 위쪽을 바라본다.
- 시작 위치에서 각 방까지의 최단 거리: 현관 0, 거실 19, 주방 26, 침실 42, 작업실 85걸음. 작업실이 가장 깊은 곳이다(story §7.2).

**물건** (23개, 모두 E로 조사 가능. ★ = Shell 진입 필수, story §9.8)

조사 방식은 story §9.1~9.4를 따른다. 증거나 스토리 단서가 아닌 물건은 평범한 메시지만 출력하며, 조사해도 증거, 스토리 진행, Shell 진입 조건에 영향이 없다. 주방 식탁은 맵에서 제외했다(2026-11-19 사용자 결정).

| 방 | 물건 | 화면 표시 | x | y | 크기 |
|---|---|---|---|---|---|
| 현관 | 현관문 도어락 (아래 외벽) | `[도어락]` | 10~17 | 24 | 8×1 |
| 현관 | 신발장 | `신발장` 상자 | 2~9 | 18~20 | 8×3 |
| 현관 | 우산꽂이 | `[우산꽂이]` | 19~28 | 18 | 10×1 |
| 현관 | 현관 매트 | `[매트]` | 20~25 | 23 | 6×1 |
| 주방 | 냉장고 | `냉장고` 상자 | 2~9 | 2~5 | 8×4 |
| 주방 | 싱크대 | `싱크대` 상자 | 11~18 | 2~4 | 8×3 |
| 주방 | 식기 건조대 | `건조대` 상자 | 21~28 | 2~4 | 8×3 |
| 주방 | ★ 원두 봉투 | `[원두 봉투]` | 2~12 | 8 | 11×1 |
| 주방 | 수납장 | `수납장` 상자 | 2~9 | 9~11 | 8×3 |
| 주방 | ★ 주방 쓰레기통 | `[쓰레기통]` | 2~11 | 16 | 10×1 |
| 침실 | 침대 | 침대 그림 안에 `침대` | 32~44 | 2~6 | 13×5 |
| 침실 | ★ 사진 액자 | `[액자]` | 46~51 | 2 | 6×1 |
| 침실 | 아날로그 시계 | `[시계]` | 46~51 | 3 | 6×1 |
| 침실 | ★ 옷장 | `옷장` 그림 | 54~62 | 2~6 | 9×5 |
| 침실 | 빨래 바구니 | `[빨래 바구니]` | 32~44 | 12 | 13×1 |
| 침실 | 창문 (위 외벽) | `[======]` | 46~53 | 1 | 8×1 |
| 작업실 | 컴퓨터 (Shell 진입) | 모니터 그림 안에 `컴퓨터` | 72~85 | 2~8 | 14×7 |
| 작업실 | 책상 서랍 | `[서랍]` | 65~70 | 8 | 6×1 |
| 작업실 | 커피잔 | `[커피잔]` | 87~94 | 8 | 8×1 |
| 작업실 | 의자 | `[의자]` | 80~85 | 10 | 6×1 |
| 작업실 | 프린터 | `프린터` 상자 | 90~97 | 2~4 | 8×3 |
| 작업실 | 작업실 쓰레기통 | `[쓰레기통]` | 65~74 | 12 | 10×1 |
| 거실 | 책장 | `책장` 상자 | 60~75 | 21~23 | 16×3 |

- 프린터 접근: 컴퓨터와 커피잔 오른쪽에 3칸 통로(x95~97, y8)와 x86 통로가 있다. 프린터 인접 칸은 왼쪽 (89, 2~4)와 아래쪽 (90~97, 5) 11곳이며, 모두 도달할 수 있다.
- 물건 직사각형 전체가 장애물이다. 컴퓨터 받침대 양옆의 빈칸처럼 보이는 곳도 컴퓨터 영역(x72~85, y2~8)에 포함된다.

**맵** (한글은 터미널에서 2칸을 차지한다. 보는 환경에 따라 한글이 있는 줄은 정렬이 어긋나 보일 수 있다.)

```text
     0000000000111111111122222222223333333333444444444455555555556666666666777777777788888888889999999999
     0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789
  0     CASE 01   김재윤의 집
  1   +-[ 주방 ]-------------------+--[ 침실 ]-----[======]----------+--[ 작업실 ]---------------------+
  2   |+------+ +------+  +------+ | +-----------+ [액자]  +-------+ |       +------------+    +------+|
  3   ||냉장고| |싱크대|  |건조대| | |  _______  | [시계]  |  옷장 | |       |  +------+  |    |프린터||
  4   ||      | +------+  +------+ | | |  침대 | |         |  |||  | |       |  |컴퓨터|  |    +------+|
  5   |+------+                    | | |_______| |         |  |||  | |       |  +------+  |            |
  6   |                            | +-----------+         +-------+ |       +------------+            |
  7   |                            |                                 |             ||                  |
  8   |[원두 봉투]                 |                                 |[서랍]    ___||___    [커피잔]   |
  9   |+------+                    |                                 |                                 |
 10   ||수납장|                    |                                 |               [의자]            |
 11   |+------+                    |                                 |                                 |
 12   |                            | [빨래 바구니]                   |[쓰레기통]                       |
 13   |                            +--------------    ---------------+-----------------------    ------+
 14   |                                                                                                |
 15   |                                                                                                |
 16   |[쓰레기통]                                                                                      |
 17   +----------------------------+                                                                   |
 18   |+------+         [우산꽂이] |                                                                   |
 19   ||신발장|                                                                                        |
 20   |+------+                                                                                        |
 21   |                                                          +--------------+                      |
 22   |           @                |                             |     책장     |                      |
 23   |                  [매트]    |                             +--------------+                      |
 24   +--------[도어락]--[ 현관 ]--+-------------[ 거실 ]----------------------------------------------+
```

---

## 5. Evidence System

규칙의 기준: story.md §6, interfaces §9.

| ID | Evidence | 사건 데이터상 역할 |
|---|---|---|
| E-01 | Guardian 접근 및 삭제 시도 로그 | 11/13 21:48 Evidence 접근 실패 3회 등 (B 작성, 런타임 로그 아님) |
| E-02 | 감사 보고서 수정 기록 | 21:52 보고서의 유출 내용 삭제 |
| E-03 | 현관 스마트 도어락 로그 | 21:28 진입, 22:05 퇴장 |

- 파일을 읽어도 자동 등록되지 않는다. 등록 명령은 어떤 파일에든 쓸 수 있다. 증거가 아니면 `"다른 증거를 등록해 주세요."`를 표시하고 그대로 계속한다.
- Guardian이 수락한 ID만 B가 로컬에 기록한다(승인 전 로컬 기록 금지). Guardian은 같은 ID를 다시 받아도 중복 집계하지 않는다.
- 수락 후 로컬 기록이 실패하면 같은 명령으로 재시도할 수 있다. Guardian은 다시 1로 응답하고 B가 기록한다.
- Guardian 통신 실패(전송 실패, 응답 타임아웃, 연결 끊김)는 세션 동안 `UNAVAILABLE`로 처리된다. 이후 재시도는 `SHELL_HOOK_FAILED`를 반환한다 (interfaces §9.2, §9.3, §10.4).
- Evidence 해제는 자동이다. 세 번째 증거가 Guardian에서 승인되고 B가 로컬에 기록하면 A의 `request_unlock`이 1회 호출된다. Guardian의 `UNLOCK_RESULT` 승인 후에만 접근이 열린다. 레지스트리는 초기화되지 않으므로 해제 요청은 세션당 최대 1회다. 세 번째 증거의 로컬 기록이 실패하면 해제 요청은 보내지 않고, 재시도해서 기록되는 시점에 요청한다 (interfaces §6.4).
- Guardian은 범인을 판정하지 않는다.

---

## 6. Story Consistency

기준은 `docs/story.md`이며 이 문서는 그 내용을 다시 정의하지 않는다. 구현 시 특히 지킬 점은 다음과 같다.

- 사망 원인·방법은 특정하지 않는다. 디지털 증거 조작 추적이 중심이다 (story §2.3).
- 회사 출입기록: 내용상 퇴근 23:10, mtime 21:50 KST. 이 모순이 반전 단서다 (story §5, §10.4).
- 세 가지 시간(사건 시간, 플레이어 조사 시간, 파일 메타데이터 시간)을 구분한다 (story §4.3).
- 모든 스토리 시각은 KST다. 표시 방법은 interfaces §5를 따른다.

---

## 6A. 작업 항목, 선행 조건, 통합 순서

### 6A.1 Phase 0 — 설계 승인 (완료, T1)

- 2026-11-19 사용자가 interfaces.md v3.0 r3(T2 수정 포함)와 이 문서를 공식 개발 기준으로 확정했다. 별도 팀 승인 절차는 없다.
- 팀에는 변경된 인터페이스와 담당 모듈 영향을 안내한다.
- 남은 미결정 사항(interfaces §15)은 해당 항목을 구현하기 전에 정한다.

### 6A.2 Phase 1 — 헤더 확정 (모든 구현의 선행 조건)

각 담당자가 interfaces §2의 헤더를 **그대로** 작성한다. 구현은 컴파일되는 스텁이면 된다.

| 담당 | 헤더 |
|---|---|
| B | `evidence_policy.h`, `evidence.h`, `filesystem.h`, `shell.h` |
| C | `guardian.h`, `ipc.h` (현재 저장소의 `ipc.h`는 v2.0 이전 번호이므로 교체) |
| A | `game.h`, `main.c`의 새 `shell_run` 호출 |

### 6A.3 Phase 2 — 독립 개발

| 담당 | 작업 | 선행 | 단독 테스트 |
|---|---|---|---|
| A | 맵·이동·충돌 리뷰와 개선 (A-02~A-08) | — | tmux 회귀 |
| A | 근접 조사·메시지·재조사 (story §9) | 맵 | tmux 회귀 |
| A | 상태 머신(`INVESTIGATION` 포함), 수사 노트, 선택, 엔딩, 재도전 (A-09, A-13~A-16) | — | `NOTE_CLOSED`를 반환하는 Shell 스텁, 스텁 증거 레지스트리 |
| A | 훅, 응답 대기, 이벤트 큐, 가용성 상태 (A-12, A-17~A-20) | Phase 1 | 테스트용 Guardian 스텁: 수락·거부·타임아웃·종료 시나리오 |
| A | 게임 측 감시 스레드 (A-22~A-26): 생성, 시그널 차단, `guardian_poll_event` 루프, mutex·condvar, 종료 요청, join | Phase 1 | Guardian 스텁, 스레드 수 확인, 종료 시 join, Ctrl+C가 메인 스레드로 가는지 |
| B | 사건 데이터 파일 (B-13~B-19, B-33~B-37) | story.md | 내용·시각 검토 |
| B | `filesystem_prepare_case()`, KST 표시 | 데이터 | `TZ=UTC`에서 `stat` 확인 |
| B | 등록 명령(Guardian 우선 등록), 자동 해제 트리거 (B-21~B-26, B-38) | Phase 1 | 기록용 스텁 훅으로 ACCEPTED/REFUSED/FAILED 반환. 세 번째 기록 시 `request_unlock` 1회 호출 확인 |
| B | 접근 강제, 회수 시 cwd 이동 (B-20) | — | 단위 테스트 |
| B | 메모 뷰어, `NOTE_CLOSED`, `quit_requested` 처리 | 접근 강제 | 스텁 훅 |
| B | 타임라인 (B-27, B-28, B-30, B-32) | 데이터 | 단위 테스트 |
| C | 프로세스·IPC·검증·시그널·종료 (C-01~C-12) | Phase 1 | `tests/` 드라이버 |
| C | Guardian Monitor Thread와 inotify (C-13~C-19) | 프로세스 | 감시 디렉터리 조작 |
| C | 저장소·정책·실패 기록 (C-10, C-11, C-25, C-27) | `evidence_policy.h` | 0~3개 등록, 중복 재전송, 해제 요청 |
| C | 런타임 로그와 조회 (C-18, C-31~C-34) | IPC | 드라이버 |

### 6A.4 Phase 3 — 부분 통합 (의존 순서)

1. A ↔ B Shell: 새 `shell_run`, `SHELL_EXIT_*` 전환, `quit_requested`
2. A ↔ B Filesystem/Evidence: `filesystem_prepare_case`, `evidence_init`/`cleanup`, A-13 목록
3. A ↔ C: `guardian_start`/`stop`, 게임 측 감시 스레드를 통한 응답 대기·이벤트 큐. Makefile에 `-pthread`
4. B ↔ C: `evidence_policy.h`를 양쪽에서 컴파일
5. A ↔ B ↔ C: 훅을 통한 등록 → 해제 → 접근 활성화

### 6A.5 Phase 4 — 전체 흐름

story.md §8.1의 1~17단계 시나리오와 interfaces §14.2 체크리스트.

### 6A.6 Phase 5 — 최종 테스트

경고 0 빌드, 이상 경로, 자원 해제(`/proc/<pid>/fd`, 좀비·고아 프로세스), 문서 정리, 시연 준비.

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
- `story.md`(스토리·게임플레이), 본 문서, `interfaces.md`(API)를 기준으로 작업한다.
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
| A | 이동·충돌. 수사 노트(`INVESTIGATION`) 진입·표시. 게임 측 감시 스레드: 생성 실패 처리, 스레드 2개 확인, `guardian_*` 호출이 감시 스레드에서만 일어나는지, 종료 시 `guardian_stop` 전에 join. 근접 조사 규칙(상하좌우 1칸, 대각선·장애물 불가, 최근접, 동률 우선순위). 메시지 표시 중 입력 차단과 `SPACE`/`ENTER` 닫기. 상태 전환, 엔딩·재도전. Ctrl+C(집, Shell, 훅 대기 중). 터미널 크기 변경. Guardian 스텁으로 수락·거부·응답 지연(타임아웃)·자식 종료·ID 불일치·이벤트 큐 overflow 확인 |
| B | 명령, 샌드박스 탈출 방지. Evidence 접근 강제(모든 명령)와 회수 시 cwd 이동. 등록 판별, Guardian 우선 등록(스텁 훅으로 ACCEPTED/REFUSED/FAILED), `evidence_register` 실패 후 재시도(재시도 시점에 자동 해제 1회). 자동 해제 트리거(세 번째 기록 시 1회, 중복 등록 시 호출 없음, `request_unlock`이 FAILED를 반환하면 접근 비활성 유지·재요청 없음). 뷰어 열기/닫기와 `NOTE_CLOSED`. `quit_requested`와 `SHELL_EXIT_QUIT`. `TZ=UTC`에서 KST `stat`, mtime 값 |
| C | 시작·종료, 시작 실패 시 자원 해제. 메시지 크기·`MSG_TRUNC`·잘못된 타입·NUL 없음 거부. 등록 0~3개, 같은 ID 재전송(중복 집계 없음), 해제 판정. 생성·수정·삭제 감지. 로그 조회 개수. `SIGINT` 무시, EOF 시 종료, `guardian_stop` 타임아웃 후 `SIGKILL`. fd 누수 |

### 9.4 Integration Tests

interfaces.md §14.2 체크리스트를 따른다. 핵심 시나리오는 다음과 같다.

1. 시작 → 집 탐색 → 작업실 컴퓨터 `E` → Shell
2. 잠긴 Evidence 접근 거부
3. 잘못된 파일 등록 → `"다른 증거를 등록해 주세요."` → 계속
4. E-01, E-02, E-03 등록 → 세 번째 등록 명령 안에서 자동 해제 요청 → 승인 메시지 → Evidence 접근 가능 (그 전에는 거부)
5. `exit` 후 재진입해도 접근 유지
6. 메모 열기(전환 없음) → 닫기 → Evidence 화면 → 범인 선택
7. 오답 → CASE UNRESOLVED → `다시 추리하기` → 정답 → CASE CLOSED → 종료
8. 이상 경로: Guardian 자식 kill, 응답 지연, Ctrl+C, 게임 `SIGKILL` 후 고아 프로세스 없음

---

## 10. Development Phases

§6A로 대체한다. Phase 0(설계 승인) → 1(헤더) → 2(독립 개발) → 3(부분 통합) → 4(전체 흐름) → 5(최종 테스트).

---

## 11. 미정 사항

전체 목록은 interfaces.md §15에 있다. 이 문서와 관련된 항목은 다음과 같다.

| 항목 | 결정 주체 |
|---|---|
| 등록 명령 이름 | B |
| 메모 뷰어 닫기 키, Evidence 화면 재표시 후 키 대기 여부 | B, A |
| 잘못된 등록 메시지 표시 방식 | B |
| `stat`의 atime·ctime 표시 여부 | B, 사용자 |
| A-13 수사 노트 진입 단축키(HOME)와 닫기 방법 | 사용자(A) |
| 런타임 Guardian 로그의 개발·시연용 접근 방식 (구현 단계에서 결정, 플레이어 기능 금지) | A |
| C 종료 타임아웃·로그 경로·형식 | C |
| story.md §14.2의 A 세부 사항 (좌표, 동률 우선순위, 메시지 박스, 시계, 선택 화면, 엔딩 연출) | 사용자 |

---

## 12. Reference Documents

- `docs/story.md`: 스토리·게임플레이 기준
- `docs/interfaces.md`: 모듈 계약 기준 (v3.0 r2)
- `docs/development.md`: 작업·순서·테스트
- `docs/architecture.md`: 미작성

**CASE ZERO는 세 개의 독립 모듈을 하나의 프로그램으로 통합하는 팀 프로젝트다. 각 담당자는 자신의 모듈을 구현하는 동시에 전체 시스템에서 해당 모듈이 맡는 역할을 이해해야 한다.**
