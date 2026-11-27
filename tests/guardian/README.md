# C4 파일 감시 단독 테스트

저장소 루트에서 실행한다. 실제 사건 파일은 사용하지 않으며, 테스트는 임시 폴더를 생성하고 정상 종료 시 제거한다.

```bash
build_dir=$(mktemp -d)
gcc -std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -pthread -Isrc/guardian src/guardian/monitor.c tests/guardian/test_monitor.c -o "$build_dir/test_monitor"
timeout 20s "$build_dir/test_monitor"
```

## 검증 범위

- 생성, 수정, 삭제, 이름 변경 이벤트와 읽기 무시
- 이벤트 없는 상태 및 결과 파이프 포화 상태에서 종료
- 시작·종료 50회 및 시작 실패 50회 후 FD·스레드 수 복원
- FD 제한으로 초기화 도중 실패했을 때 정리
- 감시 대상 삭제 및 긴 이름 오류의 전달, 스레드 종료 상태 확인

## C 내부 연동 계약

- guardian_monitor_start는 Guardian의 fork 이후 자식에서 호출한다. 테스트에서는 단독 프로세스에서 호출한다.
- guardian_monitor_event_fd의 FD는 빌려 쓰는 값이다. 직접 읽거나 닫지 않고 poll에 사용한다.
- guardian_monitor_next_event는 1일 때만 출력이 유효하다. 0은 아직 없음, -1은 오류 또는 감시 종료이며 errno를 확인한다. 스레드가 종료돼도 파이프에 남은 이벤트를 먼저 반환한다.
- 이벤트 수신과 guardian_monitor_stop은 하나의 소유 스레드에서 직렬로 수행한다.
- guardian_monitor_stop은 종료 요청 → 깨우기 → join → FD 정리 순서다. 포인터가 NULL이면 이미 해제된 상태다. 오류 시 포인터가 남아 있으면 해제되지 않았으므로 유지해야 한다.
- 스레드 종료만으로 파이프 FD에 EOF가 생기지 않는다. 처리기는 유한한 poll 대기 후에도 guardian_monitor_next_event를 호출해 종료 상태를 확인해야 한다.
- GUARDIAN_MONITOR_ERROR 수신이나 감시 종료는 Guardian의 MONITOR 오류로 변환한다. 감시 중단 후에도 인증 IPC는 계속 제공한다.
- 이벤트 종류는 내부 enum이다. IPC 전송 시 GuardianFileChange/GuardianErrorCode로 명시적으로 변환해야 한다.
- 대상 폴더 바로 아래 항목만 감시한다. 하위 폴더 내부는 재귀 감시하지 않는다.
- 이름 변경은 삭제·생성으로 전달한다. 읽기와 atime 변경은 감시하지 않는다. 이벤트 개수는 고정되지 않는다.
- 감시 큐 오버플로, 감시 대상 소실, 127바이트를 넘는 이름은 감시 오류로 처리한다.
- 이 모듈은 IPC 소켓, ncurses, 증거 등록, 해금 정책, 런타임 로그를 구현하지 않는다.

## 현재 상태

단독 모듈 컴파일·테스트 완료. 기존 게임 make 빌드 통과.
Guardian IPC 처리기와의 연결 및 MSG_FILE_CHANGED/MSG_ERROR 전달 테스트는 아직 수행하지 않았다.
루트 Makefile은 변경하지 않았으므로 현재 게임 빌드에는 monitor.c가 포함되지 않는다.

# C2 Guardian 프로세스 단독 테스트

저장소 루트에서 빌드한다. 테스트는 프로세스 시그널, Linux /proc,
서브리퍼를 사용하며 전용 임시 디렉터리에서 실행한다.

```bash
build_dir=$(mktemp -d)
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -DNDEBUG -pthread \
   -Isrc/guardian -Isrc/evidence src/guardian/guardian.c \
   src/guardian/monitor.c tests/guardian/test_lifecycle.c \
   -Wl,--wrap=send -o "$build_dir/test_lifecycle"
(cd "$build_dir" && timeout 15s ./test_lifecycle)
```

- 실제 Guardian과 C4 감시 모듈로 시작·종료 50회, FD·스레드·자식 회수를 검사한다.
- 로그 초기화 실패, 없는 감시 경로, FD 부족을 검사한다.
- 테스트 실행 파일에서만 START_RESULT를 바꿔 메시지 검증과 시작 제한 시간을 검사한다.
- 부모 SIGKILL 후 EOF 종료, 자식 비정상 종료, 정지된 자식의 강제 회수를 검사한다.
- 기존 test_stub은 C1 스텁을 검증한 드라이버다. C2 실행은 위 드라이버를 사용한다.

# C3 Guardian IPC 단독 테스트

저장소 루트에서 아래 명령으로 C3의 실제 부모·자식 통신과 판정을 검증한다.
전송 결함 주입은 테스트 실행 파일에만 링크한다.

```bash
build_dir=$(mktemp -d)
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -DNDEBUG -pthread \
   -Isrc/guardian -Isrc/evidence src/guardian/guardian.c \
   src/guardian/monitor.c tests/guardian/test_ipc.c \
   -Wl,--wrap=send -o "$build_dir/test_ipc"
(cd "$build_dir" && timeout 15s ./test_ipc)
```

증거 0~3개 해제 판정, 중복 제출, 비증거 거부와 ID 일치, 양방향 메시지
검증, EAGAIN, 자식 종료 후 수신 실패, 새 세션 초기화를 확인한다.

# C4 감시 IPC 통합 테스트

실제 Guardian 자식, 감시 모듈, 게임 감시 스레드와 Shell을 링크한다.
저장소 루트에서 빌드하고 전용 임시 디렉터리에서 실행한다.

```bash
build_dir=$(mktemp -d)
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -pthread \
   -Isrc/game -Isrc/guardian -Isrc/shell -Isrc/evidence -Isrc/filesystem -Isrc/timeline \
   $(pkg-config --cflags ncursesw 2>/dev/null) tests/guardian/test_monitor_ipc.c \
   src/game/game.c src/guardian/guardian.c src/guardian/monitor.c \
   src/shell/shell.c src/evidence/evidence.c src/filesystem/filesystem.c \
   src/timeline/timeline.c $(pkg-config --libs ncursesw 2>/dev/null || echo -lncursesw) \
   -o "$build_dir/test_monitor_ipc"
(cd "$build_dir" && timeout 20s ./test_monitor_ipc)
```

- 생성·수정·삭제를 게임 큐에서 확인한다.
- 감시 디렉터리를 이동하거나 삭제한 뒤 MONITOR 오류와 인증 IPC 지속을 검사한다.
- 400개 파일을 생성·수정·삭제하는 동안 등록 응답 ID와 해제 판정을 확인한다.
  전송 버퍼가 바쁘면 Guardian에 응답 1개와 감시 메시지 1개를 각각 보관하고
  응답을 먼저 전송한다. 게임 이벤트 큐의 표시 항목 드롭은 A4 규칙을 따른다.
- 종료 뒤 자식이 회수되고 부모 FD 수가 초기값으로 복원되는지 검사한다.

# C5 Guardian 런타임 로그 단독 테스트

저장소 루트에서 빌드한 뒤 전용 작업 디렉터리에서 실행한다. 디스크 쓰기
오류는 이 테스트 실행 파일의 링크에서만 주입한다.

```bash
build_dir=$(mktemp -d)
cc -std=c11 -Wall -Wextra -Wpedantic -Werror -O2 -DNDEBUG -pthread \
   -Isrc/guardian -Isrc/evidence src/guardian/guardian.c \
   src/guardian/monitor.c tests/guardian/test_log.c \
   -Wl,--wrap=write -o "$build_dir/test_log"
(cd "$build_dir" && timeout 15s ./test_log)
```

- KST 타임스탬프, 시작·종료·감시·등록·해제·오류 기록, 해제 실패 횟수를 검사한다.
- 살아 있는 Guardian의 파일과 IPC 조회 결과를 비교하고, 최대 64개와 `LOG_END` 개수를 확인한다.
- 이전 실행의 로그도 이어서 조회한다. 재시작 후 이전 STOP과 새 START의 순서 및 해제 실패 횟수 초기화를 확인한다.
- 실행 중 쓰기 오류는 비치명적이다. 같은 장애가 이어지는 동안 한 번 알리고, 쓰기 회복 후 재발하면 다시 알린다.
