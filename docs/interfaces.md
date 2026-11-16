# CASE ZERO — Module Interface Specification

**Project:** CASE ZERO  
**Team:** 13  
**Version:** 1.0

> 이 문서는 CASE ZERO의 모듈 간 공개 인터페이스를 정의한다. 모든 팀원과 AI 에이전트는 본 문서의 함수 원형, 데이터 구조, IPC 규칙 및 반환값 규약을 준수해야 한다.

---

## 1. Interface Design Principles

### 1.1 General Rules

1. 각 모듈은 공개 헤더 파일(.h)을 제공한다.
2. 다른 모듈은 공개 헤더를 include하여 기능을 사용한다.
3. 다른 모듈의 내부 구현 파일(.c)을 직접 include하지 않는다.
4. 공개 함수의 이름, 반환형, 매개변수는 임의로 변경하지 않는다.
5. API 변경 시 관련 모듈에 영향을 공유한다.
6. 공통 데이터 구조체는 한 곳에서 정의하고 재사용한다.
7. 함수의 성공 및 실패 조건을 명확히 정의한다.

### 1.2 Module Ownership

| Module | Owner | Directory |
|---|---|---|
| Game | A | `src/game/` |
| Shell | B | `src/shell/` |
| Filesystem | B | `src/filesystem/` |
| Evidence | B | `src/evidence/` |
| Timeline | B | `src/timeline/` |
| Guardian | C | `src/guardian/` |

---

## 2. Shared Data Types

### 2.1 GuardianEvent

파일: `src/guardian/guardian.h`

```c
typedef struct {
    int type;
    int value;
    char message[128];
} GuardianEvent;
```

용도:

Guardian Process에서 Game Process로 전달되는 이벤트 정보를 저장한다.

| Field | Meaning |
|---|---|
| `type` | 이벤트 종류 |
| `value` | 이벤트 결과 또는 상태 |
| `message` | 이벤트 설명 |

### 2.2 GuardianMessage

파일: `src/guardian/ipc.h`

```c
typedef struct {
    int type;
    char evidence_id[16];
    char data[128];
} GuardianMessage;
```

용도:

Game Process와 Guardian Process 사이의 IPC 메시지 형식이다.

| Field | Meaning |
|---|---|
| `type` | 메시지 종류 |
| `evidence_id` | 증거 ID |
| `data` | 추가 데이터 |

두 프로세스는 반드시 동일한 구조체 정의를 사용한다.

---

## 3. Guardian API

담당: C  
호출 담당: A

파일: `src/guardian/guardian.h`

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

기능:

- IPC 채널 생성
- Guardian Process 생성
- Guardian 초기화
- 감시 대상 경로 전달
- Guardian 내부 Monitor Thread 시작

반환값:

- `0`: 성공
- `-1`: 실패

호출 시점:

게임 초기화 단계.

### 3.2 guardian_submit_evidence()

```c
int guardian_submit_evidence(const char *evidence_id);
```

기능:

- Game Process에서 증거 ID를 Guardian에 전달한다.
- Guardian은 전달받은 ID를 등록 목록에 저장한다.
- 중복 ID는 중복 등록하지 않는다.

반환값:

- `0`: IPC 전달 성공
- `-1`: 전달 실패

주의:

이 함수의 성공은 증거의 내용이 유효하다는 의미가 아니다. B가 먼저 증거를 검증해야 한다.

### 3.3 guardian_request_unlock()

```c
int guardian_request_unlock(void);
```

기능:

- Guardian에 Evidence 접근 인증을 요청한다.

반환값:

- `0`: 요청 전송 성공
- `-1`: 요청 전송 실패

실제 승인 결과는 `guardian_poll_event()`를 통해 확인한다.

### 3.4 guardian_poll_event()

```c
int guardian_poll_event(int timeout_ms, GuardianEvent *event);
```

기능:

- Guardian에서 전달한 이벤트를 확인한다.
- 지정한 시간 동안 이벤트를 기다린다.

반환값:

- `1`: 이벤트 수신
- `0`: 시간 초과
- `-1`: 통신 오류

`event`는 유효한 포인터여야 한다.

### 3.5 guardian_stop()

```c
void guardian_stop(void);
```

기능:

- Guardian 종료 요청
- Monitor Thread 종료
- 파일 감시 자원 정리
- Guardian Process 회수
- IPC 파일 디스크립터 정리

게임 종료 시 반드시 호출한다.

---

## 4. Evidence API

담당: B  
호출 담당: A

파일: `src/evidence/evidence.h`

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

증거 시스템을 초기화한다.

반환값:

- `0`: 성공
- `-1`: 실패

### 4.2 evidence_register()

```c
int evidence_register(const char *evidence_id);
```

기능:

- 증거 ID가 유효한지 검사한다.
- 중복 등록 여부를 확인한다.
- 신규 증거를 등록한다.

반환값:

- `1`: 신규 등록 성공
- `0`: 이미 등록된 증거
- `-1`: 잘못된 ID 또는 등록 실패

초기 필수 증거:

```text
E-01
E-02
E-03
```

### 4.3 evidence_is_complete()

```c
int evidence_is_complete(void);
```

기능:

필수 증거 3개가 모두 등록되었는지 확인한다.

반환값:

- `1`: 완료
- `0`: 미완료

### 4.4 evidence_cleanup()

```c
void evidence_cleanup(void);
```

증거 시스템의 자원을 정리한다.

---

## 5. Shell API

담당: B  
호출 담당: A

파일: `src/shell/shell.h`

현재 프로토타입에서 사용 중인 호출 형태:

```c
shell_run("data/case01");
```

B는 기존 `shell.h`에 정의된 함수 원형과 구현을 유지한다.

Shell의 함수 원형을 변경할 경우 A와 협의한다.

Shell은 게임과 독립적으로 동작하는 자체 터미널 인터페이스를 제공한다.

Evidence 디렉터리 접근은 Guardian 승인 상태와 연동한다.

---

## 6. IPC Specification

담당: C

### 6.1 Communication Method

다음 방식을 사용한다.

```c
socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv);
```

특징:

- 로컬 프로세스 간 양방향 통신
- 메시지 단위 송수신
- 별도 네트워크 서버 불필요

### 6.2 Message Types

공통 메시지 유형:

| Type | Direction | Description |
|---|---|---|
| `MSG_START` | Game → Guardian | Guardian 초기화 |
| `MSG_REGISTER_EVIDENCE` | Game → Guardian | 증거 ID 전달 |
| `MSG_UNLOCK_REQUEST` | Game → Guardian | 인증 요청 |
| `MSG_SHUTDOWN` | Game → Guardian | 종료 요청 |
| `MSG_FILE_CHANGED` | Guardian → Game | 파일 변경 이벤트 |
| `MSG_UNLOCK_RESULT` | Guardian → Game | 인증 결과 |
| `MSG_ERROR` | Guardian → Game | 오류 전달 |

실제 enum 상수는 `ipc.h`에 정의한다.

### 6.3 Message Flow

#### Guardian Start

```text
Game
 |
 | MSG_START
 v
Guardian
 |
 | Initialize Monitor
 v
Monitor Thread Started
```

#### Evidence Registration

```text
Game
 |
 | MSG_REGISTER_EVIDENCE
 | evidence_id = "E-01"
 v
Guardian
 |
 | Store Evidence ID
 v
Response / Event
```

#### Unlock Request

```text
Game
 |
 | MSG_UNLOCK_REQUEST
 v
Guardian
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
Game
```

### 6.4 IPC Rules

- 모든 메시지는 `GuardianMessage` 형식을 사용한다.
- 메시지 송수신 크기를 검증한다.
- 문자열은 고정 크기 배열의 범위를 초과하지 않도록 한다.
- 예상하지 못한 메시지 유형은 오류로 처리한다.
- IPC 오류 발생 시 프로그램이 비정상 종료되지 않도록 한다.
- Guardian 종료 시 남은 메시지 및 자원을 정리한다.

---

## 7. Monitor Interface

담당: C

파일: `src/guardian/monitor.h`

Monitor 모듈은 Guardian Process 내부에서 실행된다.

기능:

- 감시 디렉터리 초기화
- inotify watch 등록
- 파일 생성 감지
- 파일 수정 감지
- 파일 삭제 감지
- 이벤트 전달
- 자원 정리

감시 대상:

```text
data/case01/Evidence/
```

사용 기술:

```c
inotify_init1()
inotify_add_watch()
read()
poll()
pthread_create()
pthread_join()
```

Monitor Thread는 C의 Guardian 모듈에서 생성하고 종료한다.

A는 Monitor Thread를 직접 생성하거나 제어하지 않는다.

---

## 8. Evidence Registration and Authentication Flow

증거 검증은 B가 담당하고 Guardian 인증은 C가 담당한다.

전체 흐름:

```text
Player
  |
  v
Investigate File
  |
  v
B: Validate Evidence
  |
  v
evidence_register()
  |
  v
A: Receive Result
  |
  v
guardian_submit_evidence()
  |
  v
C: Store Evidence ID
  |
  v
All Required IDs Received?
  |
  +---- NO ----> Continue Investigation
  |
  +---- YES ---> Unlock Request
                    |
                    v
                Guardian
                    |
                    v
             Unlock Result
                    |
                    v
                Game (A)
                    |
                    v
             Evidence Access
```

중요 사항:

- B가 검증하지 않은 증거를 A가 임의로 Guardian에 전달하지 않는다.
- C는 증거의 스토리적 진실성을 판단하지 않는다.
- Guardian은 등록된 증거 ID의 충족 여부만 판단한다.
- 실제 Evidence 접근 허용은 A와 B의 게임 및 Shell 로직에서 처리한다.

---

## 9. Error Handling

모든 공개 API는 오류 상황을 명확히 처리한다.

### 9.1 General

- 잘못된 포인터는 거부한다.
- 잘못된 증거 ID는 거부한다.
- 중복 증거는 중복 등록하지 않는다.
- IPC 실패를 성공으로 처리하지 않는다.
- 프로세스 생성 실패 시 열린 파일 디스크립터를 정리한다.
- 스레드 생성 실패 시 Guardian 초기화를 실패 처리한다.
- Guardian 종료 시 자원을 회수한다.

### 9.2 Return Value Convention

| Return | Meaning |
|---|---|
| `0` | 성공 또는 요청 전달 성공 |
| `1` | 신규 증거 등록 성공 또는 이벤트 수신 |
| `0` in `evidence_is_complete()` | 증거 미완료 |
| `-1` | 오류 |
| `0` in `guardian_poll_event()` | 이벤트 시간 초과 |

함수별 반환 규칙이 우선한다.

---

## 10. Integration Rules

### 10.1 Header Files

- 공개 API는 반드시 헤더 파일에 선언한다.
- 헤더 파일은 include guard를 사용한다.
- 공통 구조체는 중복 정의하지 않는다.
- 다른 모듈의 내부 구현에 의존하지 않는다.

### 10.2 Source Files

- `.c` 파일은 담당 모듈 내부 구현을 담당한다.
- 다른 모듈의 `.c` 파일을 직접 include하지 않는다.
- 전체 빌드는 프로젝트 루트의 Makefile에서 수행한다.

### 10.3 API Changes

공개 API를 변경해야 하는 경우:

1. 변경 사유를 설명한다.
2. 영향을 받는 모듈을 확인한다.
3. 관련 담당자에게 변경 내용을 공유한다.
4. 헤더와 구현을 함께 수정한다.
5. 호출하는 모듈도 함께 테스트한다.

### 10.4 Integration Test Checklist

- [ ] `guardian_start()` 정상 동작
- [ ] Guardian Process 생성 확인
- [ ] IPC 메시지 송수신 확인
- [ ] `evidence_register()` 정상 동작
- [ ] 중복 증거 처리 확인
- [ ] 필수 증거 3개 충족 여부 확인
- [ ] 인증 거부 결과 확인
- [ ] 인증 승인 결과 확인
- [ ] `guardian_poll_event()` 이벤트 수신 확인
- [ ] 파일 변경 이벤트 감지 확인
- [ ] Guardian 로그 기록 확인
- [ ] `guardian_stop()` 정상 동작
- [ ] 프로세스 및 스레드 자원 정리 확인
- [ ] 전체 프로그램 빌드 및 실행 확인

---

## 11. AI Agent Instructions

모든 AI 코딩 에이전트는 다음 사항을 준수한다.

1. 작업 전에 `development.md`와 `interfaces.md`를 읽는다.
2. 현재 저장소의 실제 소스 코드와 헤더 파일을 확인한다.
3. 공통 API를 임의로 변경하지 않는다.
4. 담당하지 않는 모듈의 내부 구현을 대신 작성하지 않는다.
5. 필요한 기능이 다른 모듈에 있다면 공개 API를 사용한다.
6. API가 부족하면 담당자에게 필요한 인터페이스를 제안한다.
7. 구현 후 컴파일과 단위 테스트를 수행한다.
8. 실제 테스트하지 않은 결과를 성공했다고 보고하지 않는다.
9. 변경한 파일과 다른 모듈에 미치는 영향을 설명한다.

**이 문서의 핵심 원칙은 모듈 간 인터페이스의 일관성을 유지하여 독립 개발과 최종 통합을 보장하는 것이다.**

**End of Specification**