<div align="center">

# 🔍 CASE ZERO

### System Programming Team Project · ELEC462 Team 13

<br/>

![Language](https://img.shields.io/badge/Language-C11-00599C?style=for-the-badge&logo=c&logoColor=white)
![Build](https://img.shields.io/badge/Build-GCC_+_Makefile-6D00CC?style=for-the-badge)
![OS](https://img.shields.io/badge/OS-Ubuntu_24.04_(WSL2)-E95420?style=for-the-badge&logo=ubuntu&logoColor=white)
![UI](https://img.shields.io/badge/UI-ncursesw-4B8BBE?style=for-the-badge)
![Thread](https://img.shields.io/badge/Thread-pthread-2E8B57?style=for-the-badge)
![IPC](https://img.shields.io/badge/IPC-socketpair_SEQPACKET-B8860B?style=for-the-badge)

<br/>

**House Exploration · Forensic Shell · Guardian Process**
리눅스 터미널에서 직접 명령어를 입력해 사건을 조사하는 디지털 포렌식 추리 게임

</div>

---

## 📌 Overview

CASE ZERO는 시스템프로그래밍 과목 팀 프로젝트로 만든 **Linux 터미널 기반 디지털 포렌식 추리 게임**입니다.

> 사건 현장에 켜진 채 남겨진 피해자의 컴퓨터를 **리눅스 명령어로 직접 조사**해 단서를 모으고, 범인을 지목하는 터미널 추리 게임.

플레이어는 디지털 포렌식 수사관이 되어, 사건 다음 날(11월 14일) 프리랜서 보안 개발자 김재윤의 집에 투입됩니다.

1. ncurses로 그린 집 안을 돌아다니며 물건을 조사합니다.
2. 작업실 컴퓨터에 들어가 **직접 구현한 Linux 유사 Shell**로 문서, 메신저, 이메일, 로그, 파일 수정 시각(mtime)을 분석합니다.
3. 찾은 파일을 증거로 등록하면, 피해자가 만든 보안 프로그램 **Guardian**(별도 프로세스)이 판정합니다.
4. 증거 세 개(E-01~E-03)가 모두 승인되면 잠겨 있던 `Evidence` 폴더가 열리고, 그 안의 자료를 읽은 뒤 범인을 지목합니다.

게임 내용 자체가 시스템 프로그래밍 개념(파일, 디렉터리, 숨김 파일, 메타데이터, 프로세스, IPC, 스레드, inotify)을 수사 도구로 사용하도록 설계했습니다.

> ⚠️ **스포일러 주의**: `docs/story.md`, `docs/development.md`, `data/case01/`에는 범인과 결말이 그대로 들어 있습니다. 직접 플레이할 분은 먼저 게임을 해 보세요.

---

## 🎥 Demo Preview

<p align="center">
  <img src="docs/demo_preview.gif" width="850" alt="CASE ZERO 데모 GIF">
</p>
<p align="center">
  <b>Briefing → House → Shell → Guardian</b><br/>
  사건 브리핑, 집 탐색, Shell 조사, inotify 감시 알림, Guardian 자식 프로세스와 강제 종료 시험
</p>

---

## 🧭 Table of Contents

* [Overview](#-overview)
* [Key Features](#-key-features)
* [System Architecture](#-system-architecture)
* [Component Overview](#-component-overview)
* [Tech Stack](#-tech-stack)
* [Project Structure](#-project-structure)
* [Build](#-build)
* [Run](#-run)
* [Test](#-test)
* [Demo Checklist](#-demo-checklist)
* [System Programming Points](#-system-programming-points)
* [Known Limitations](#-known-limitations)
* [Team](#-team)
* [Summary](#-summary)

---

## ✨ Key Features

| 구분 | 기능 | 설명 |
| --- | --- | --- |
| 🏠 House | 사건 브리핑 | 시작 시 사건 개요와 수사 목표를 보여 주고 `Enter`로 수사 시작 |
| 🚶 House | 집 탐색 | 현관·거실·주방·침실·작업실 5개 공간을 `WASD`/방향키로 이동, 벽·물건 충돌 처리 |
| 🔎 House | 근접 조사 | 상하좌우 1칸 안의 물건을 `E`로 조사. 조사 메시지·메모 출력, 게임 내 시계 |
| 📓 House | 수사 노트 | `Tab`으로 등록한 증거와 아직 비어 있는 자리(힌트 한 줄) 확인 |
| 💻 Shell | Linux 유사 Shell | `ls [-a]`, `cd`, `pwd`, `cat`, `stat`, `help`, `clear`, `exit` |
| ⏱️ Shell | 포렌식 도구 | `timeline`(수정 시각순 정렬), `relate`(등록한 증거 사이의 연결 고리) |
| 🔎 Shell | 조사 명령 | `grep`(문자열 검색), `find`(이름으로 파일 찾기), `head`·`tail`(앞/뒤 N줄), `wc`(줄·단어·바이트 수), 파이프 `\|`(최대 3단계) |
| 🗂️ Shell | 샌드박스 | 사건 폴더 밖으로 나갈 수 없고, 잠긴 `Evidence`는 어떤 명령·경로로도 접근 불가 |
| 🧾 Evidence | 증거 등록 | `register FILE`. Guardian이 먼저 승인한 증거만 로컬에 기록, 중복 집계 없음 |
| 🛡️ Guardian | 인증 프로세스 | `fork`로 만든 별도 프로세스가 증거를 판정하고, 세 증거가 모이면 Evidence 해제 승인 |
| 👁️ Guardian | 파일 감시 | `inotify`로 `Evidence/`의 생성·수정·삭제를 감지해 게임 화면에 알림 |
| 📄 Shell | 최종 메모 뷰어 | Evidence 안의 메모를 전용 뷰어로 열람, 닫으면 범인 선택으로 전환 |
| ⚖️ Game | 범인 지목·엔딩 | 관계자 세 명 중 한 명 선택. 오답이면 인물별 힌트와 `다시 추리하기` |
| 🧹 System | 안전 종료 | `Ctrl+C`·`SIGTERM`·`SIGHUP` 어디서 받아도 스레드 join, Guardian 회수, 터미널 복구 |

---

## 🧱 System Architecture

CASE ZERO는 **두 개의 프로세스**로 동작합니다. 게임 프로세스가 시작할 때 Guardian 프로세스를 `fork`하고, 둘은 `socketpair(AF_UNIX, SOCK_SEQPACKET)` 한 쌍으로만 통신합니다. Shell에서 파이프를 실행하는 동안에는 단계마다 임시 자식 프로세스를 `fork`해 `pipe`로 연결하고, 끝나면 모두 회수합니다.

```mermaid
flowchart LR
    subgraph GAME["게임 프로세스 (case01)"]
        direction TB
        MAIN["메인 스레드<br/>ncurses 화면 · 상태 머신"]
        SHELL["Shell<br/>명령 처리 · 샌드박스"]
        EVI["증거 레지스트리<br/>evidence_policy.h"]
        GMT["게임 측 감시 스레드<br/>guardian_poll_event 루프"]
        MAIN -->|"shell_run(dir, hooks)"| SHELL
        SHELL -->|"evidence_register"| EVI
        SHELL -.->|"ShellHooks<br/>submit / unlock / quit"| MAIN
        MAIN <-->|"요청 슬롯 · 응답 대기<br/>이벤트 큐 (mutex · condvar)"| GMT
    end

    subgraph GUARD["Guardian 프로세스 (fork)"]
        direction TB
        IPC["IPC 처리기<br/>증거 저장소 · 해제 판정"]
        MON["Guardian 감시 스레드<br/>inotify"]
        LOG[("logs/guardian.log")]
        MON -->|"내부 파이프"| IPC
        IPC --> LOG
    end

    GMT <==>|"socketpair<br/>SOCK_SEQPACKET"| IPC
    MON -.->|"감시"| DIR[("data/case01/Evidence/")]
```

### 게임 상태 흐름

```mermaid
stateDiagram-v2
    [*] --> BRIEFING: 게임 시작
    BRIEFING --> HOME: Enter
    HOME --> INVESTIGATION: Tab (수사 노트)
    INVESTIGATION --> HOME: Tab
    HOME --> SHELL: 작업실 컴퓨터에서 E
    SHELL --> HOME: exit
    SHELL --> ACCUSATION: 최종 메모를 읽고 닫음
    ACCUSATION --> ENDING_UNRESOLVED: 오답
    ENDING_UNRESOLVED --> ACCUSATION: 다시 추리하기
    ACCUSATION --> ENDING_CLOSED: 정답
    HOME --> [*]: q
    ENDING_CLOSED --> [*]
```

### 증거 등록과 Evidence 자동 해제

```mermaid
sequenceDiagram
    participant P as 플레이어
    participant S as Shell (메인 스레드)
    participant M as 게임 측 감시 스레드
    participant G as Guardian 프로세스

    P->>S: register FILE
    S->>S: 파일 → 증거 ID 판별
    alt E-01~E-03 중 하나
        S->>M: submit_evidence 훅 (증거 ID)
        M->>G: MSG_REGISTER_EVIDENCE
        G-->>M: MSG_REGISTER_RESULT (승인)
        M-->>S: 응답 전달 (최대 3000ms 대기)
        S->>S: 로컬 레지스트리에 기록
        opt 세 번째 증거가 기록됨
            S->>M: request_unlock 훅 (세션당 1회)
            M->>G: MSG_UNLOCK_REQUEST
            G-->>M: MSG_UNLOCK_RESULT
            M-->>S: 승인 → Evidence 접근 허용
        end
    else 읽을 수 있지만 증거가 아닌 파일
        S->>M: submit_evidence 훅 (EVIDENCE_ID_NONE)
        M->>G: MSG_REGISTER_EVIDENCE
        G-->>M: MSG_REGISTER_RESULT (거부)
        M-->>S: 응답 전달 (최대 3000ms 대기)
        S-->>P: Guardian 판정 "증거로 인정되지 않음"
        S-->>P: "다른 증거를 등록해 주세요."
    end
```

증거가 아닌 파일도 Guardian에 보내 판정을 받지만, 로컬에는 아무것도 기록하지 않습니다(`evidence_register()`를 `EVIDENCE_ID_NONE`으로 호출하지 않음). 없는 파일, 일반 파일이 아닌 것, 잠긴 `Evidence/` 안의 파일은 Guardian에 보내지 않고 바로 "다른 증거를 등록해 주세요."를 출력합니다. Guardian이 승인하기 전에는 로컬에 기록하지 않습니다. 통신 실패(전송 실패, 3000ms 응답 없음, 연결 끊김)가 나면 그 세션 동안 Guardian을 사용할 수 없는 상태로 바꾸고 Evidence를 다시 잠급니다.

---

## 🧩 Component Overview

| 🏠 Game (A) | ↔ | 💻 Shell · Filesystem · Evidence (B) | ↔ | 🛡️ Guardian (C) |
| --- | --- | --- | --- | --- |
| **집 탐색, 화면, 통합** | | **수사 도구와 사건 데이터** | | **증거 인증과 파일 감시** |
| 집 맵, 이동, 조사, 상태 머신, 엔딩을 그리고, Shell과 Guardian을 연결합니다. Guardian과의 통신은 게임 측 감시 스레드가 맡습니다. | | 플레이어가 입력하는 Shell, 사건 파일과 시각, 증거 판별·등록, Evidence 접근 제한, 최종 메모 뷰어를 담당합니다. | | 별도 프로세스로 동작하며 증거를 판정하고 해제를 승인합니다. inotify로 Evidence 폴더를 감시하고 런타임 로그를 남깁니다. |

---

### 🏠 Game — `src/game/`

<p align="center"><img src="docs/house.png" width="850" alt="집 탐색 화면"></p>

| 기능 | 설명 |
| --- | --- |
| 사건 브리핑 | 시작 화면에서 사건 개요와 수사 목표를 보여 주며, 이 동안 게임 시간은 흐르지 않습니다. |
| 집 탐색 | 100×30 화면에 5개 공간과 물건 23개를 배치했습니다. 벽 그리기와 충돌 판정이 같은 함수를 씁니다. |
| 근접 조사 | 상하좌우 1칸 안에서 가장 가까운 물건을 조사합니다. 메시지가 열려 있는 동안 이동이 막힙니다. |
| Shell 진입 조건 | 집 안의 필수 물건을 모두 조사해야 작업실 컴퓨터로 Shell에 들어갈 수 있습니다. |
| 수사 노트 | 등록한 증거의 ID·제목, 미등록 자리의 힌트 한 줄을 보여 줍니다. |
| 게임 측 감시 스레드 | `guardian_poll_event()`로 Guardian 메시지를 받아 응답 슬롯과 이벤트 큐(32개)에 넣습니다. |
| 범인 지목·엔딩 | 메모를 닫으면 범인 선택으로 넘어가고, 오답이면 인물별 힌트를 보여 준 뒤 재도전합니다. |
| 종료 처리 | 시그널을 받으면 감시 스레드 종료·join → Guardian 종료·회수 → ncurses 정리 순서로 끝냅니다. |

---

### 💻 Shell · Filesystem · Evidence — `src/shell/`, `src/filesystem/`, `src/evidence/`, `src/timeline/`

<p align="center"><img src="docs/shell.png" width="850" alt="Shell 화면"></p>

| 기능 | 설명 |
| --- | --- |
| 명령 처리 | `ls [-a]`, `cd`, `pwd`, `cat`, `stat`, `grep`, `find`, `head`, `tail`, `wc`, `timeline`, `register`, `relate`, `help`, `clear`, `exit`와 파이프 `\|`(최대 3단계). 작은따옴표·큰따옴표 경로를 지원합니다. 외부 프로그램을 실행하지 않고 모두 C로 직접 구현했습니다. |
| 샌드박스 | 사건 폴더 fd 하나를 기준으로 `openat`/`fstatat`과 `O_NOFOLLOW`로 경로를 따라가 바깥으로 나갈 수 없습니다. |
| Evidence 접근 제한 | 잠긴 동안 `Evidence`는 모든 명령과 경로 표기(`./`, `../`, 중복 `/`, `-`로 시작하는 경로, 대소문자를 바꾼 `evidence` 등)에서 거부되고, 권한이 회수되면 루트로 이동합니다. 파이프는 모든 단계를 실행 전에 검사하고, 심볼릭 링크는 `O_NOFOLLOW`로 따라가지 않습니다. 우회 회귀 테스트 2346회 시도가 모두 차단됩니다. |
| 사건 데이터 준비 | 시작할 때 `utimensat`으로 사건 파일의 수정 시각을 이야기 속 시각에 맞춥니다. |
| KST 표시 | 호스트 `TZ`와 관계없이 `stat`·`timeline`의 시각을 KST로 표시합니다. |
| 증거 등록 | 파일을 증거 ID로 판별하고, Guardian이 승인한 경우에만 로컬 레지스트리에 기록합니다. 세 번째 기록 순간 해제를 1회 요청합니다. |
| 최종 메모 뷰어 | Evidence 메모를 전용 화면으로 보여 주며, 80×20보다 작으면 크기 안내를 띄웁니다. |
| 화면 크기 변경 | 입력 중에 창 크기가 바뀌면 입력 중이던 명령을 실행하지 않고 취소합니다. |

---

### 🛡️ Guardian — `src/guardian/`

<p align="center"><img src="docs/guardian.png" width="850" alt="Guardian 파일 감시 알림과 프로세스 구조"></p>

| 기능 | 설명 |
| --- | --- |
| 프로세스 관리 | `fork`로 시작하고, 종료 요청 후 응답이 없으면 `SIGKILL` 뒤 `waitpid`로 회수합니다. |
| 시그널 처리 | 자식은 `SIGINT`·`SIGQUIT`·`SIGHUP`·`SIGTSTP`를 무시하고, 부모가 죽어 소켓이 EOF가 되면 스스로 끝납니다. |
| IPC | `SOCK_SEQPACKET` 메시지 12종을 주고받습니다. 크기·`MSG_TRUNC`·타입·NUL 종료를 양방향으로 검증하고 `MSG_NOSIGNAL`로 보냅니다. |
| 증거 저장소 | 권위 있는 증거 저장소입니다. 같은 증거를 다시 받아도 중복 집계하지 않고, 세 증거가 모두 있을 때만 해제를 승인합니다. |
| 파일 감시 | Guardian 안의 감시 스레드가 `inotify`로 `Evidence/`의 생성·수정·삭제를 감지해 `MSG_FILE_CHANGED`로 알립니다. |
| 런타임 로그 | 시작·종료·감시·등록·해제·오류를 KST 시각과 함께 `logs/guardian.log`에 남깁니다(개발·시연용). |

---

## 🧰 Tech Stack

| 구분 | 사용 기술 |
| --- | --- |
| Language | C11 (`-std=c11 -Wall -Wextra -Wpedantic`) |
| Build | GCC, Makefile, pkg-config |
| UI | ncursesw (한글 와이드 문자) |
| Process | `fork`, `waitpid`, `kill` |
| IPC | `socketpair(AF_UNIX, SOCK_SEQPACKET)` |
| Thread | pthread (mutex, condition variable, `pthread_sigmask`) |
| File Monitoring | inotify |
| Test | C 테스트 드라이버, tmux 기반 화면 테스트(bash) |
| Target OS | Ubuntu 24.04 (WSL2) |

---

## 📁 Project Structure

```text
CASE_ZERO/
├── Makefile
├── README.md
├── CONTRIBUTING.md
├── data/
│   └── case01/              # 사건 데이터 (피해자 컴퓨터의 파일)
│       ├── Documents/
│       ├── Messenger/
│       ├── Logs/
│       ├── Evidence/        # Guardian이 보호하는 폴더
│       └── (숨김 파일)
├── docs/                    # ⚠️ 스포일러 포함
│   ├── story.md             # 게임 내용·문구·플레이 흐름 기준
│   ├── interfaces.md        # 모듈 간 계약 (헤더, IPC, 종료 순서)
│   ├── development.md       # 요구사항, 역할, 기능 ID
│   └── contributions.md     # 기능 ID별 담당자와 구현 PR
├── src/
│   ├── game/                # A: main.c, game.c/.h
│   ├── shell/               # B: shell.c/.h
│   ├── filesystem/          # B: filesystem.c/.h
│   ├── evidence/            # B: evidence.c/.h, evidence_policy.h
│   ├── timeline/            # B: timeline.c/.h
│   └── guardian/            # C: guardian.c/.h, ipc.h, monitor.c/.h
└── tests/
    ├── a/                   # 게임·감시 스레드·훅·전체 흐름
    ├── b/                   # Shell·접근 제한·등록·화면 크기
    └── guardian/            # Guardian 프로세스·IPC·inotify·로그
```

실행하면 저장소 루트에 `case01`(실행 파일)과 `logs/guardian.log`(Guardian 런타임 로그)가 생깁니다.

---

## 🔧 Build

### 1. 패키지 설치

```bash
sudo apt update
sudo apt install -y build-essential pkg-config libncurses-dev
```

화면 테스트(`tests/a/*.sh`, `tests/b/*.sh`)를 돌리려면 `tmux`가 추가로 필요합니다.

```bash
sudo apt install -y tmux
```

### 2. 프로젝트 빌드

저장소 루트에서 실행합니다.

```bash
make
```

빌드가 끝나면 루트에 실행 파일 `case01`이 생깁니다.

### 3. 빌드 결과 삭제

```bash
make clean   # case01과 logs/ 삭제
```

---

## 🚀 Run

**저장소 루트에서** 실행합니다. 사건 데이터를 상대 경로 `data/case01`에서 읽습니다.

```bash
./case01
```

- 터미널은 **100×30 이상**이어야 합니다(Shell은 80×20 이상). 작으면 크기 안내만 표시합니다.
- 한글이 깨지면 UTF-8 로케일인지 확인합니다(`locale`에서 `UTF-8`).

### 조작법

| 화면 | 키 | 동작 |
| --- | --- | --- |
| 브리핑 | `Enter` | 수사 시작 |
| 집 | `W` `A` `S` `D` / 방향키 | 이동 |
| 집 | `E` | 가까운 물건 조사, 작업실 컴퓨터에서 Shell 진입 |
| 집 | `Space` / `Enter` | 조사 메시지 닫기 |
| 집 · 수사 노트 | `Tab` | 수사 노트 열기 · 닫기 |
| 집 | `q` | 게임 종료 |
| Shell | `help` | 명령어 도움말 |
| Shell | `exit` | 집으로 돌아가기 |
| 어디서나 | `Ctrl+C` | 안전 종료 |

### Shell 명령어

| 명령 | 설명 |
| --- | --- |
| `ls [-a] [DIR]` | 파일 목록 (`-a`: 숨김 파일 포함) |
| `cd [DIR]` | 폴더 이동 |
| `pwd` | 현재 위치 |
| `cat FILE` | 파일 내용 보기 |
| `stat FILE` | 파일 정보 (수정 시각 등, KST) |
| `grep [-i] [-n] PATTERN FILE...` | 파일에서 고정 문자열 찾기 (`-i`: 영문 대소문자 무시, `-n`: 줄 번호, 파일이 여럿이면 `파일명:` 표시) |
| `find [DIR] [-name PATTERN]` | 이름으로 파일 찾기 (`-name '*.log'`처럼 와일드카드 사용, 사건 폴더 기준 경로로 정렬해 출력) |
| `head [-n N] FILE` | 파일 앞부분 N줄 보기 (기본 10줄, N은 1~1000) |
| `tail [-n N] FILE` | 파일 뒷부분 N줄 보기 (기본 10줄, N은 1~1000) |
| `wc FILE` | 줄 수, 단어 수, 바이트 수 |
| `CMD \| CMD [\| CMD]` | 파이프. 최대 3단계. 첫 명령은 `cat`·`grep`·`head`·`tail`·`find`·`ls`·`timeline`, 다음 명령은 FILE 없는 `grep [-i] [-n] PATTERN`·`head [-n N]`·`tail [-n N]`·`wc` (예: `cat Logs/access.log \| grep 21: \| head -n 5`) |
| `timeline` | 파일을 수정 시각순으로 보기 |
| `register FILE` | 파일을 증거로 등록 (Guardian 인증) |
| `relate` | 등록한 증거 사이의 연결 고리 보기 (증거 2개 이상) |
| `clear` `help` `exit` | 화면 지우기, 도움말, 집으로 돌아가기 |

---

## 🧪 Test

별도의 `make test`는 없고, 담당별로 `tests/` 아래에 테스트가 있습니다. 모두 저장소 루트에서 실행합니다. 화면 테스트는 `tmux`와 UTF-8 로케일이 필요합니다.

### A — 게임 (`tests/a/`)

```bash
make                     # 실제 게임 빌드 (화면 테스트 일부가 사용)
make -C tests/a          # 테스트용 대역(double) 빌드
make -C tests/a test-monitor
tests/a/full_flow_test.sh
```

| 테스트 | 검증 내용 |
| --- | --- |
| `test-monitor` (`monitor_stub_test`, `monitor_fake_test`, `shutdown_join_test`, `hook_test`) | 감시 스레드의 응답 대기·타임아웃·이벤트 큐 overflow·프로토콜 위반, join 실패 주입, 훅 동작 |
| `briefing_test.sh` | 브리핑 화면 표시, Enter로만 진행, 작은 화면, Ctrl+C |
| `clock_notice_test.sh` | 게임 내 시계, Guardian 사용 불가 알림 |
| `event_display_test.sh` | Evidence 폴더 외부 변경 시 HOME 알림 |
| `auth_flow_test.sh` | 실제 Guardian과 등록·자동 해제·응답 타임아웃 |
| `accusation_test.sh` | 범인 선택 → 오답 → 재도전 → 정답 → 종료 |
| `full_flow_test.sh` | 대역 없이 게임 한 판 전체와 Guardian 회수 |

### B — Shell · Evidence (`tests/b/`)

`.sh` 테스트는 스스로 빌드합니다. `.c` 테스트는 파일 첫 주석에 적힌 `gcc` 명령으로 빌드합니다.

```bash
tests/b/b_shell_resize_test.sh
tests/b/b_note_resize_test.sh
```

| 테스트 | 검증 내용 |
| --- | --- |
| `b_unit_test.c` | 증거 레지스트리, 사건 파일 시각(KST), 타임라인 |
| `b_access_bypass_test.c` | 잠긴 Evidence를 경로 표기로 우회할 수 없음 |
| `b_ls_repeat_test.c` | 루트 `ls` 반복 시 빈 목록이 나오지 않고 fd 누수 없음 |
| `b_register_retry_test.c` | Guardian 승인 후 로컬 기록 실패 → 재시도 → 해제 1회 |
| `b_help_test.c` | `help` 문구 |
| `b_shell_search_test.c` | grep, find, head/tail, wc 출력과 fd 누수 없음 |
| `b_shell_pipe_test.c` | 파이프 출력·3단계·따옴표 안의 `\|`·잘못된 조합 거부, EPIPE·출력 상한, 좀비·fd 누수 없음 |
| `b_note_resize_test.sh` | 작은 화면에서 메모 뷰어, 닫은 뒤 크기 변경 |
| `b_shell_resize_test.sh` | 입력 중 크기 변경 시 명령 취소, 닫힌 입력에서 종료 |

### C — Guardian (`tests/guardian/`)

빌드 명령과 검증 범위는 [`tests/guardian/README.md`](tests/guardian/README.md)에 있습니다.

| 테스트 | 검증 내용 |
| --- | --- |
| `test_monitor.c` | inotify 생성·수정·삭제 감지, 시작·종료 50회 후 fd·스레드 수 복원 |
| `test_lifecycle.c` | 프로세스 시작·종료 50회, 부모 SIGKILL 후 EOF 종료, 정지된 자식 강제 회수 |
| `test_ipc.c` | 증거 0~3개 해제 판정, 중복 제출, 메시지 검증, 자식 종료 후 수신 실패 |
| `test_monitor_ipc.c` | 실제 Guardian·감시 스레드·Shell 연동, 파일 400개 변경 중 등록 응답 |
| `test_log.c` | 런타임 로그 기록·조회, 쓰기 오류 주입 |

---

## 🎬 Demo Checklist

* [ ] `make` 경고 0으로 빌드
* [ ] 100×30 터미널에서 `./case01` 실행, 브리핑 확인 후 `Enter`
* [ ] 집 안을 이동하며 물건 조사, 조사 메시지 닫기
* [ ] `Tab`으로 수사 노트 열기 (빈 증거 자리와 힌트)
* [ ] 필수 조사 전 작업실 컴퓨터 → 진입 거부 메시지
* [ ] 필수 조사 후 작업실 컴퓨터 → Shell 진입
* [ ] `ls -a`, `cd`, `cat`, `stat`, `timeline`으로 조사
* [ ] `grep`, `find`, `head`/`tail`, `wc`와 파이프(예: `cat … | grep … | head -n 5`)로 조사
* [ ] 잠긴 `Evidence` 접근 거부 확인
* [ ] 증거가 아닌 파일 `register` → "다른 증거를 등록해 주세요."
* [ ] 증거 E-01~E-03 등록, `relate` 확인
* [ ] 세 번째 등록에서 Evidence 자동 해제 메시지
* [ ] `exit` 후 다시 들어와도 Evidence 접근 유지
* [ ] 최종 메모 열기 → 닫기 → 범인 선택 화면
* [ ] 오답 → CASE UNRESOLVED → `다시 추리하기`
* [ ] 정답 → CASE CLOSED → 종료
* [ ] 실행 중 다른 터미널에서 프로세스 구조 확인 (`pstree -p`: 게임 + Guardian 자식, 프로세스당 스레드 2개)
* [ ] 실행 중 `data/case01/Evidence/`에 파일 생성 → 집 화면에 감시 알림
* [ ] 시연용으로 만든 파일 삭제 (`Evidence/`는 사건 데이터 폴더)
* [ ] `Ctrl+C` 종료 후 남은 Guardian 프로세스 없음, `logs/guardian.log` 확인

<!-- 위 체크리스트는 시연 순서다. 증거 파일 이름·범인 이름은 시연 대본(저장소 밖)에만 둔다. -->

---

## 🧩 System Programming Points

| 구분 | 사용 요소 | 적용 위치와 목적 |
| --- | --- | --- |
| Process Control | `fork`, `waitpid`, `kill(SIGKILL)` | Guardian 프로세스 생성, 종료 타임아웃 후 강제 종료·회수 (C) |
| Pipe | `pipe2`, `fork`, `waitpid`, `poll`, `SIGPIPE` 무시, `memfd_create` | Shell 파이프: 단계마다 자식 프로세스를 파이프로 연결, 마지막 출력과 오류만 부모가 읽고 모든 자식 회수, 시간·출력 상한, `tail` 입력 보관 (A, Shell 영역) |
| IPC | `socketpair(AF_UNIX, SOCK_SEQPACKET)`, `send(MSG_NOSIGNAL)`, `recv(MSG_TRUNC)` | 게임 ↔ Guardian 메시지 12종, 경계 보존·크기 검증 (C) |
| Multi-threading | `pthread_create`, `pthread_join`, mutex, `pthread_cond_timedwait` | 게임 측 감시 스레드와 메인 스레드의 응답 슬롯·이벤트 큐 보호, 3000ms 응답 대기 (A) |
| Signal Handling | `sigaction`, `pthread_sigmask`, `SIG_IGN` | 시그널은 메인 스레드만 받게 하고 안전 종료, Guardian 자식은 터미널 시그널 무시 (A, C) |
| I/O Multiplexing | `poll`, `pipe2` | Guardian의 IPC·감시 이벤트 대기, 감시 스레드 → 처리기 내부 파이프 (C) |
| File Monitoring | `inotify_init1`, `inotify_add_watch` | `Evidence/` 생성·수정·삭제 감지 (C) |
| File System | `openat`, `fstatat`, `fdopendir`, `O_NOFOLLOW`, `fnmatch`, `lseek` | 사건 폴더 fd 기준 샌드박스, 심볼릭 링크로 탈출 방지, find 재귀 순회, tail 두 번 읽기 (B) |
| File Metadata | `utimensat`, `stat`의 mtime | 사건 파일 수정 시각 설정, `stat`·`timeline` 포렌식 단서 (B) |
| Time | `clock_gettime` | 응답 대기 기한, 로그 시각, 파이프 10초 제한 (A, C) |
| Terminal UI | ncursesw, `KEY_RESIZE` | 집·Shell·노트·뷰어 화면, 한글 폭 처리, 창 크기 변경 대응 (A, B) |

---

## 🚧 Known Limitations

[`docs/contributions.md`](docs/contributions.md)의 "알려진 제한 사항"에서 옮겼습니다.

- `timeline`은 파일을 최대 128개까지 나열합니다.
- 최종 메모 뷰어는 파일 앞 4095바이트까지만 읽습니다.
- Shell 화면이 최소 크기보다 작은 동안 입력이 닫히면, 종료 시그널이나 화면 크기 복구 전까지 대기 루프를 빠져나오지 못합니다. 일반 입력 경로는 `ERR` 100회 연속 시 Shell을 오류로 끝냅니다.
- `grep`은 고정 문자열만 찾습니다(정규식 아님). `-i`는 영문 대소문자만 무시합니다.
- 파이프는 최대 3단계이고, 단계당 출력은 256 KiB, 실행 시간은 10초로 제한합니다.
- 255바이트를 넘는 줄은 파이프에서 여러 줄로 나뉘어 다음 명령에 전달됩니다.
- `find`는 깊이 16단계, 결과 4096개까지만 찾습니다.
- B-32(파일 무결성 비교)와 선택 항목 B-29, B-31, C-03, C-28, C-29는 구현하지 않았습니다.

---

## 👥 Team

| 이름 | 학번 | 담당 |
| --- | --- | --- |
| 김민재 (팀장) | 2023004116 | Game / UI / 통합 / 게임 측 감시 스레드 |
| 김도연 | 2022110512 | Shell / Filesystem / Forensics / Evidence |
| 이은호 | 2022116712 | Guardian / IPC / inotify / 보안 정책 |

### 역할 상세

| 팀원 | 구현 내용 |
| --- | --- |
| 김민재 | 집 맵·이동·충돌·근접 조사, 게임 상태 머신, 사건 브리핑, 수사 노트, 범인 선택·엔딩·재도전, `ShellHooks`, 게임 측 감시 스레드(생성·`guardian_poll_event` 루프·mutex/condvar·종료 요청·join), 이벤트 표시, 시그널·종료 처리, Makefile, 전체 흐름 테스트, 최종 제출 시 Shell 조사 명령(`grep`·`find`·`head`·`tail`·`wc`)과 파이프 추가 |
| 김도연 | Linux 유사 Shell과 명령어, 사건 데이터(`data/case01/`)와 파일 시각, KST 표시, 샌드박스와 Evidence 접근 제한, 증거 판별·등록·중복 방지, 자동 해제 트리거, `timeline`·`relate`, 최종 메모 뷰어 |
| 이은호 | Guardian 프로세스 생성·종료·회수, `socketpair` IPC와 메시지 검증, 증거 저장소와 해제 판정, inotify 파일 감시 스레드, 런타임 로그, 자식 프로세스 시그널 처리 |

기능 ID별 담당자와 구현 PR은 [`docs/contributions.md`](docs/contributions.md)에 있습니다.

---

## 📊 Summary

| 항목 | 내용 |
| --- | --- |
| 프로젝트명 | CASE ZERO |
| 장르 | Linux 터미널 기반 디지털 포렌식 추리 게임 |
| 핵심 구조 | 게임 프로세스(메인 스레드 + 감시 스레드) ↔ Guardian 프로세스(IPC 처리기 + inotify 스레드), 파이프 실행 중에만 단계별 임시 자식 프로세스(`fork` + `pipe`, 끝나면 회수) |
| 플레이 흐름 | 브리핑 → 집 탐색 → Shell 조사 → 증거 3개 등록 → Evidence 해제 → 범인 지목 |
| Shell 명령 | 16개 (`ls`, `cd`, `pwd`, `cat`, `stat`, `grep`, `find`, `head`, `tail`, `wc`, `timeline`, `register`, `relate`, `help`, `clear`, `exit`) |
| IPC 메시지 | 12종 |
| Evidence 우회 회귀 테스트 | 2346회 시도 모두 차단 (경로 표기 483, 조사 명령 828, 파이프 1035) |
| 코드 규모 | `src/` 약 6,300줄, `tests/` 약 5,500줄 (2026-12-20 main 기준) |
| 개발 환경 | Ubuntu 24.04 (WSL2), C11, GCC, Makefile, ncursesw, pthread |

---

<div align="center">

### 🔍 Walk the house, open the shell, convince the Guardian.

**House · Shell · Guardian**

</div>
