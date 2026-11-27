# CASE_ZERO 실행 가이드 (11/23~11/27)

2026-11-23 · 김민재

## 0. 한눈에 보기

마감은 11/27(금)입니다. A-01~A-26, B-01~B-38, C-01~C-34를 모두 구현하고, story §8.1의 1~17단계를 처음부터 끝까지 한 판 플레이할 수 있으면 성공입니다. 각자 자기 순서표(3~5장)를 위에서부터 하나씩 따라가면 됩니다.

**이 문서와 세 명세의 관계**

| 문서 | 무엇을 담나 | 언제 보나 |
| --- | --- | --- |
| `docs/guide.md` (이 문서) | 누가, 어떤 순서로, 언제까지, 어떻게 합칠지 | 매일 작업을 시작할 때 |
| `docs/interfaces.md` (11/23 기준 v3.0 r3) | 모듈 간 계약: 헤더, 함수, IPC, 종료 순서 | 순서표에 적힌 §를 구현할 때 |
| `docs/story.md` | 게임 내용, 문구, 플레이 흐름 | 화면·데이터를 만들 때 |
| `docs/development.md` | 요구사항과 역할 | 작업 범위가 헷갈릴 때 |
| `AGENTS.md` (루트) | AI(Claude Code, Codex)가 지킬 규칙 | AI가 자동으로 읽음 |

이 가이드는 명세를 다시 쓰지 않고 §번호로 가리킵니다.

**문서 간 우선순위**

1. `interfaces.md`는 승인된 모듈 간 계약의 최종 기준이다.
2. `story.md`는 승인된 게임 내용과 플레이 흐름의 최종 기준이다.
3. 이 가이드의 7장은 팀이 확정한 임시 개발 결정이다.
4. 7장의 결정 중 명세 개정이 필요한 항목은 명세 개정 PR(A0)이 병합되기 전까지 구현을 시작하지 않는다.
5. 명세 개정 PR이 병합되면 개정된 명세가 최종 기준이 된다.
6. 문서 사이에 모순이 발견되면 임의로 해석하지 말고 보고한다.

**개발 원칙 6가지**

1. **main은 항상 빌드된다.** main에 들어가는 모든 PR은 `make` 경고 0을 유지한다.
2. **스텁이 먼저다.** 기능을 다 만들기 전에 컴파일되는 스텁부터 올려서 다른 사람이 기다리지 않게 한다.
3. **매일 저녁 main에 합친다.** 마지막 날 한꺼번에 합치면 반드시 깨진다.
4. **자기 파일만 고친다.** 남의 코드는 이슈나 PR 댓글로 알린다.
5. **목요일 저녁까지 한 판 플레이 가능, 금요일은 기능 동결.** 금요일에는 테스트와 버그 수정만 한다.
6. **막히면 30분 안에 공유한다.** 혼자 몇 시간 붙잡지 않는다.

## 1. 역할과 맡는 파일

세 명이 각자 자기 영역만 고칩니다. 다른 사람의 파일을 고쳐야 하면 먼저 말합니다.

| 역할 | 담당 | 맡는 것 | 맡는 파일 |
| --- | --- | --- | --- |
| A. Game / UI / 통합 / 감시 스레드 | 김민재 | 게임 화면, 상태, Shell·Guardian 연결, 감시 스레드, 종료 처리 | `main.c`, `game.c`, `game.h`, `Makefile`, `.gitignore` |
| B. Shell / Filesystem / Forensics / 증거 | B | 커스텀 셸, 피해자 파일 시스템, 증거 등록·목록, 타임라인, 스토리 데이터 | Shell 소스, `src/filesystem/`, `src/evidence/`, `data/case01/` |
| C. Guardian / IPC / inotify / 보안 정책 | C | Guardian 프로세스, IPC, 파일 감시, 인증 정책, 로그 | `guardian.h`, `ipc.h`, Guardian 소스 |
| 공동 | 전원 | 테스트 드라이버와 대역 | `tests/` (각자 하위 폴더) |

> 경로는 실제 저장소 구조에 맞게 확인하고 고쳐 주세요.

**서로에게 넘겨주는 것**

- B → C: 해금 조건 `evidence_policy.h`(B-38, 완료). C는 include해서 쓰기만 합니다.
- B → A: `shell_run(dir, &hooks)`와 ShellExit, 증거 조회 함수.
- C → A: `guardian_start`/`guardian_stop`, `guardian_poll_event`, 증거 제출·해제 요청.
- A → B: Shell에 넘기는 훅(`quit_requested`, 증거 제출·해제). 실제 인증은 훅 안에서 A가 C를 호출합니다.

모두 `interfaces.md` §2에 정의돼 있고, 공개 헤더는 §2와 바이트 단위로 같아야 합니다.

## 2. 작업 흐름

작업 하나는 반나절 안에 PR로 끝낼 수 있는 크기로 합니다. 매번 아래 순서를 그대로 따릅니다.

1. 최신 main에서 브랜치를 만듭니다.
2. 순서표의 다음 작업 하나를 AI에게 요청해 구현합니다.
3. PR 전 체크를 통과하면 push하고 PR을 올립니다.
4. 연결되는 상대가 리뷰합니다. B·C의 PR은 A가, A의 연결 PR은 해당 제공자가 봅니다.
5. 병합합니다. PR은 하루를 넘기지 않습니다.

```bash
git switch main && git pull
git switch -c feat/guardian-stub        # feat/<주제>
# ... 작업 ...
make                                   # 경고 0 확인
git add -A && git commit -m "feat: Guardian 헤더 v3.0 교체와 스텁"
git push -u origin feat/guardian-stub
# GitHub에서 PR 생성
```

**AI(Claude Code, Codex)에 요청하는 법**

순서표의 작업 ID 하나만 지정합니다.

```text
docs/guide.md의 B3을 진행해줘.
```

AI는 `AGENTS.md`의 규칙을 자동으로 읽고, 이 가이드의 해당 칸과 그 칸이 가리키는 명세 절을 찾아 읽습니다. 순서표의 "요청 내용"은 AI가 해야 할 일을 적어 둔 것이라 따로 복사할 필요는 없습니다. "가이드 보고 알아서 해줘"처럼 칸을 지정하지 않으면 여러 칸을 한꺼번에 하거나 선행 조건이 없는 칸까지 손댈 수 있으니 피합니다.

AI가 "완료했습니다"라고 해도 직접 실행해 보기 전에는 PR을 올리지 않습니다. AI가 보고한 "파일별 5줄 설명"은 PR 본문에 붙입니다. 발표나 질의응답에서 자기 코드를 설명할 때 그대로 씁니다.

**PR 전 체크 (매번 동일)**

- [ ] 최신 main 위에서 `make` 경고 0
- [ ] 공개 헤더와 `interfaces.md` §2의 diff가 비어 있음
- [ ] 자기 테스트(`tests/`) 통과, 직접 실행해 봄
- [ ] PR 본문에 "연결할 때 알아야 할 것" 한두 줄: 반환값 의미, 아직 스텁인 함수, 제약

**매일 저녁 통합 (10~15분)**

매일 22:00까지 그날 PR을 병합합니다. 그다음 세 명이 main을 받아 빌드하고, 6장의 그날 확인 항목을 같이 실행해 봅니다. 끝나면 각자 3줄을 남깁니다: ① 오늘 끝낸 것 ② 내일 할 것 ③ 막힌 것.

## 3. A 김민재 순서표 (Game / UI / 통합 / 감시 스레드)

A-01~A-08, A-09, A-11은 완료됐고 다시 만들지 않습니다. A0(명세 개정)은 B5·C3·B8을 막고 있으니 화요일 오전에 가장 먼저 합니다. B/C가 필요 없는 화면 작업(A2, A3)을 먼저 하고, 연결 작업은 상대의 구현물이 main에 들어온 뒤에 합니다.

| 순서 | 날짜 | 작업 | 필요한 것 | 요청 내용 | 완료 기준 |
| --- | --- | --- | --- | --- | --- |
| A0 | 화 오전 | 인터페이스 명세 개정 | 7장 결정 사항 확정 | guide.md 7장의 확정된 결정만 반영해 interfaces.md 개정안을 작성한다. §9.2에 비증거 파일의 ID 표현과 Guardian 판정 응답을 추가하고, §6.1에 timeline·relate 명령을 추가하고, §15의 확정된 미정 항목(#1~#5, #7)을 결정대로 닫는다. 7장에 없는 내용은 추가하지 않고 기존 계약은 바꾸지 않는다. B와 C가 검토할 수 있도록 바뀐 절과 이유를 정리한 PR을 작성한다. | 기존 명세와 충돌하지 않는 개정안. B와 C의 검토 완료. 명세 개정 PR 병합. **병합 전에는 B5, C3, B8을 시작할 수 없음** |
| A1 | 월 | B Phase 1 흡수 (A-17), 통합 PR | B1이 원격 origin/feat/shell-evidence에 존재 | A 브랜치에서 origin/feat/shell-evidence를 merge commit으로 병합한다. B의 구현 코드는 수정하지 않고, A의 게임 코드를 B의 v3.0 인터페이스에 맞춘다: game_run_shell이 interfaces.md §2의 shell_run(dir, &hooks)를 호출하고 quit_requested 훅을 넘기게 고치고, state_after_shell()에서 ShellExit 4종을 상태로 매핑한다. 시작 시 filesystem_prepare_case와 evidence_init, 종료 시 evidence_cleanup을 호출한다. Evidence 접근은 기본값이 꺼져 있으므로 시작 시 shell_set_evidence_access를 호출하지 않는다(interfaces.md §12.1 6단계). Makefile에 -Isrc/evidence -Isrc/filesystem과 evidence.c, filesystem.c를 추가하고 .gitignore에 logs/를 추가한다. 통합 빌드와 회귀 테스트(기존 HOME 이동·충돌·상호작용·종료)를 한 뒤 A 통합 PR을 작성한다. B 브랜치를 삭제하거나 main에 직접 병합하지 않는다. | 경고 0 빌드. 기존 HOME 기능 회귀 없음. Shell에서 exit → HOME. evidence_init 실패 경로 처리. B 코드 변경 없음. 통합 PR이 main에 병합 |
| A2 | 화 | 수사 노트 (A-13), 조사 플래그 (A-10), 화면 전환·크기 (A-07, A-08) | A1 | 수사 노트 화면을 만든다. EVIDENCE_REQUIRED 목록을 evidence_is_registered로 조회해 등록 여부를 표시한다. HOME에서 Tab으로 열고 Tab으로 닫는다. 게임 플래그에 인증 여부와 메모 닫힘을 추가한다. 새 화면도 HOME처럼 KEY_RESIZE와 100×30 미만 경고를 처리한다. | 빈 목록 표시, 창 크기 변경 대응 |
| A3 | 화 | 범인 선택·판정·엔딩 (A-14~16) | A1 | ACCUSATION 상태에서 범인 선택 화면을 만든다. 용의자 목록을 보여 주고 화살표로 고른 뒤 Enter, "확실합니까?"로 한 번 더 확인한다(배치는 story §14.2). 엔딩 문구는 구현하면서 작성한다. 김성윤이면 정답 엔딩 후 종료, 아니면 오답 엔딩 후 ACCUSATION으로 돌아가 재도전. 테스트는 tests/에 NOTE_CLOSED를 반환하는 Shell 대역으로 한다(development §6A.3). | 대역으로 ACCUSATION → 오답 → 재도전 → 정답 → 종료 |
| A4 | 화~수 | 감시 스레드 (A-22~26) | C1 스텁 | interfaces.md §10.3, §12.1, §12.2대로 감시 스레드 함수와 루프를 구현한다: guardian_poll_event 루프, mutex로 보호하는 공유 상태(요청 슬롯 상태 머신, 이벤트 큐, UNAVAILABLE), 종료 요청 플래그. pthread_create·pthread_join을 호출하는 시작·종료 함수도 준비하되, 게임 실행 경로에는 아직 연결하지 않는다(실제 스레드 생성은 A5). 시그널은 메인 스레드만 받도록 스레드 쪽 시그널 마스크를 준비한다. Makefile에 -pthread. | 경고 0 빌드. tests/에서 C1 스텁으로 스레드 함수를 직접 실행해 -1 → UNAVAILABLE, 종료 플래그 → 루프 종료와 join 완료 확인. 게임 실행 경로에서는 아직 스레드가 생성되지 않음 |
| A5 | 수 | Guardian 시작·종료 (A-18), 감시 스레드 연결, 종료 처리 (A-21) | A4, C2 | game_init의 §12.1 [Not connected] 자리에서 guardian_start()를 먼저 호출하고, 성공하면 pthread_create()로 A4의 감시 스레드를 시작한다. fork는 반드시 스레드 생성 전에 일어나야 한다. 시작이 실패하면 스레드를 만들지 않고 UI를 띄우기 전에 종료한다. 종료 경로의 §12.2 1~4단계 자리에서는 종료 플래그를 세우고 pthread_join()을 먼저 한 뒤 guardian_stop()을 호출한다. | fork 시점 스레드 1개, 이후 스레드 2개. Ctrl+C가 메인으로. 종료 시 join → guardian_stop 순서. 게임 SIGKILL 후 고아 프로세스 없음. /proc/<pid>/fd 누수 없음 |
| A6 | 수 | Guardian 메시지 (A-12), 게임 내 시계 (A-05) | A5 | interfaces.md §6.6 훅 메시지와 UNAVAILABLE·재시작 안내를 HOME에 표시한다. story §7.6대로 게임 내 시계를 만든다: 시작 11/14 14:00, E로 물건과 상호작용할 때마다 5분 증가, 이동은 제외. 옷장 메모 문구를 story §7.6 초안으로 바꿔 §12 바탕화면 메모와 구분되게 한다. | 메시지 표시. 상호작용 1회 = 5분 증가. 옷장 문구가 story §7.6과 일치 |
| A7 | 목 | 인증 결과 처리 (A-19) | B5, C3 | Shell 훅 submit_evidence/request_unlock 안에서 Guardian에 요청하고 §10.3대로 응답을 기다린다. 해제가 승인되면 인증 플래그를 세우고 훅 안에서 shell_set_evidence_access(1)을 호출한다. 반환값 0은 전송 성공일 뿐 승인이 아니다. | §14.2 등록·해제·타임아웃 항목. Shell 재입장해도 접근 유지 |
| A8 | 목 | 이벤트 표시 (A-20) | C4 | FILE_CHANGED와 ERROR 이벤트를 큐에 넣고 Shell에서 나온 뒤 HOME에 표시한다. 우선순위는 ERROR > A-11 스토리 이벤트 > FILE_CHANGED. 큐가 넘치면 드롭하고 개수를 요약해서 보여준다. | Evidence 파일 변경 → Shell에서 나온 뒤 표시. 오버플로 요약. MONITOR 오류에도 게임 계속 |
| A9 | 목 밤 | 실제 메모 → 범인 선택 연결 | B6 | Shell이 SHELL_EXIT_NOTE_CLOSED를 돌려주면 ACCUSATION으로 가게 연결하고, 테스트 대역 없이 실제 Shell로 확인한다. | 메모 닫기 → 범인 선택 화면 |
| A10 | 금 | 전체 시나리오 테스트 | 전부 | (AI 요청 없음. 8장 체크리스트를 직접 수행) | story §8.1 1~17단계, §14.2 전체 |

C가 준비되기 전의 임시 훅 동작(FAILED 반환 + "Guardian 미연결" 표시)은 A7에서 실제 Guardian 연결로 대체되었습니다. 훅에 NULL을 넘기면 B가 로컬에만 기록해 §9.1 불변식이 깨집니다.

## 4. B 순서표 (Shell / Filesystem / Forensics / 증거)

공개 헤더와 Phase 1 스텁(B1), 해금 조건(B-38), 증거 목록·진행도(B-24, B-26)는 완료됐습니다. 스토리 문안(B7)은 코드와 상관없으니 화요일부터 틈틈이 써 둡니다.

| 순서 | 날짜 | 작업 | 필요한 것 | 요청 내용 | 완료 기준 |
| --- | --- | --- | --- | --- | --- |
| B2 | 월 | 데이터 골격 (B-13 일부) | 없음 | data/case01/에 Documents, Messenger, Logs, Evidence를 만들고 Evidence/account_handover_note.txt 초안을 넣는다. Evidence에는 다른 파일을 두지 않는다(story §6.4). 나머지 디렉터리에는 .gitkeep 대신 초안 파일을 하나씩 넣어 git이 추적하게 한다. .gitkeep은 Shell에 보인다. | 새로 clone한 저장소에 data/case01/Evidence 존재(없으면 Guardian 시작 실패, §11.2) |
| B3 | 월 | Shell 종료 처리 (B-02), KST stat (B-08, B-27) | 없음 | getnstr 입력 시도 직후와 훅 호출 직후에 hooks->quit_requested()를 확인하고 0이 아니면 즉시 SHELL_EXIT_QUIT을 반환한다(interfaces.md §6.1 rule 3). 오류는 SHELL_EXIT_ERROR. stat 시각은 §5.3대로 t + FILESYSTEM_KST_OFFSET_SECONDS를 gmtime_r로 바꿔 KST로 표시하고, mtime만 보여 준다(atime·ctime 없음). | Shell 안에서 SIGTERM → 게임 rc 143. TZ=UTC에서도 KST 출력 |
| B4 | 화 | 증거 접근 제한 (B-20, B-03~07) | B3 | shell_set_evidence_access로 저장한 값을 ls, ls -a, cd, cat, stat, 등록 명령이 모두 확인하게 한다. 권한이 없으면 Evidence 내부에 접근할 수 없고, 권한이 회수되면 현재 디렉터리를 Evidence 밖으로 옮긴다. | access(0)에서 Evidence 접근 거부, access(1)에서 허용. 회수 시 cwd 이동 |
| B5 | 화~수 | 증거 판별·등록·중복 방지 (B-21~23), 자동 해제 | B4, A0 병합 | `register <파일>` 명령을 만든다. 파일을 증거 ID로 판별하되, 증거가 아닌 파일도 거부하지 않고 개정된 §9.2대로 비증거 ID로 hooks의 submit_evidence에 넘긴다. Guardian의 판정 결과("증거로 인정되지 않음" 등)를 Shell에 한 줄로 출력한다. 조건이 채워지면 §6.4대로 request_unlock을 호출한다. E-01~E-03 파일 초안도 넣는다. tests/에 스텁 훅으로 돌리는 테스트를 추가한다. | 스텁 훅으로 0~3개 등록, 중복 등록 거부, 비증거 파일 → 판정 결과 출력, 해제 요청 호출 확인 |
| B6 | 수 | 최종 메모 뷰어 (B-07), help 갱신 (B-09) | B5 | 최종 메모를 보여주는 뷰어를 만들고, q로 닫고 하단에 "q: 닫기"를 표시한다. 닫으면 shell_run이 SHELL_EXIT_NOTE_CLOSED를 반환하게 한다. help에 register, timeline, relate를 추가한다. | 메모 닫기 → NOTE_CLOSED 반환 |
| B7 | 화~목 | 피해자 파일 시스템·스토리 데이터 (B-13~19, B-33~37) | B2 | story.md대로 data/case01/ 아래 파일을 만든다. filesystem_prepare_case가 각 파일의 mtime을 스토리 시각으로 설정하게 한다(B-18). 문안은 사람이 직접 확인한다. | TZ=UTC에서 21:50 KST 출력, mtime 1794574200 |
| B8 | 목 | 타임라인·증거 관계 (B-25, B-28~32) | A0 병합 | 개정된 interfaces.md §6.1대로 두 명령을 구현한다. `timeline`은 파일을 KST 시각순으로 나열하고, `relate`는 등록된 증거 간 관계를 보여 준다. 둘 다 Evidence 접근 권한 규칙(B4)을 따른다. | TZ=UTC에서도 timeline이 KST 순서로 출력. relate가 등록된 증거 관계 표시 |
| B9 | 금 | 버그 수정 | 전부 | — | 8장 체크리스트 |

**B5와 B8은 A0(명세 개정 PR)이 main에 병합된 뒤에 시작합니다.** 그 전에는 B4와 B7 문안을 먼저 진행합니다.

AI가 쓴 스토리 문안은 반드시 사람이 story.md와 대조합니다. 시각, 이름, 증거 내용이 하나라도 어긋나면 추리가 성립하지 않습니다.

## 5. C 순서표 (Guardian / IPC / inotify / 보안 정책)

C의 작업은 아직 시작 전이고, 일정 전체가 C1 → C2 → C3에 달려 있습니다. 시작하기 전에 `interfaces.md` §3, §7, §8을 먼저 읽습니다. C4(inotify)도 C가 맡습니다. 혼자 테스트할 수 있는 모듈이니 C2·C3와 번갈아 병렬로 진행합니다.

| 순서 | 날짜 | 작업 | 필요한 것 | 요청 내용 | 완료 기준 |
| --- | --- | --- | --- | --- | --- |
| C1 | 월 | 헤더 교체와 스텁 | 없음 | guardian.h와 ipc.h를 interfaces.md §2.5, §2.6과 바이트 단위로 같게 교체한다. 컴파일되는 guardian.c 스텁을 만든다: guardian_start는 0, guardian_poll_event는 timeout만큼 기다린 뒤 0, 증거 제출·해제·로그 요청은 -1, guardian_stop은 아무것도 안 함. 각 함수 주석에 스텁 동작을 적는다. | 명세와 헤더 diff가 비어 있음. A의 Makefile로 경고 없이 링크 |
| C2 | 화 | Guardian 프로세스 관리 (C-01~06), 시작 핸드셰이크 (C-07) | C1 | interfaces.md §7, §8대로 guardian_start를 구현한다: socketpair, fork, 자식의 시그널 정책, START/START_RESULT 핸드셰이크. 자식은 소켓 EOF에서 종료한다. guardian_stop은 SHUTDOWN 전송 후 waitpid를 2초까지 기다리고 넘으면 SIGKILL. 시작 실패 시 자원을 모두 해제한다. tests/에 시작·종료 드라이버를 추가한다. | 시작·종료 반복해도 좀비·fd 누수 없음. 실패 경로 자원 해제. 부모 SIGKILL → 자식도 종료 |
| C3 | 수 | IPC 통신 (C-08~12), 인증 정책 (C-25), 게임 연동 (C-34) | C2, B-38, A0 병합 | interfaces.md §2.6과 §8의 메시지로 증거 제출과 해제 요청을 처리한다. 개정 §9.2의 비증거 ID로 들어온 제출은 저장소에 넣지 않고 즉시 "증거로 인정되지 않음" 결과를 돌려준다. 수신 메시지는 MSG_TRUNC, 크기, NUL, 타입으로 검증하고 송신에는 MSG_DONTWAIT를 쓴다. 등록 저장소와 해제 판정은 evidence_policy.h를 include해서 그 조건을 그대로 쓴다. 응답에는 요청과 같은 ID를 넣는다. tests/ 드라이버로 0~3개 등록, 중복 재전송, 해제 판정을 테스트한다. | 드라이버로 0~3개 등록, 중복, 해제 판정 통과. 응답 ID 일치 |
| C4 | 화~수 병렬, 목 연동 | 실시간 파일 감시 (C-13~19, C-33) | 단독 가능 | inotify로 data/case01/Evidence를 감시하는 모듈을 만든다. Guardian 안의 감시 스레드가 변경을 내부 파이프로 넘기고, 게임에는 FILE_CHANGED로, 감시 오류는 ERROR(MONITOR)로 보낸다. 먼저 tests/의 단독 main에서 파일을 만들고 고치고 지우며 테스트한다. | 단독 테스트 통과 후 Guardian에 붙여 FILE_CHANGED 전달 |
| C5 | 목 | 런타임 로그 (C-18, C-31), 인증 실패 기록 (C-27), 로그 요청 (C-32) | C3 | Guardian 런타임 로그와 인증 실패 기록을 남기고, guardian_request_log에 LOG 이벤트로 응답한다. 로그는 `logs/guardian.log`에 "[시각] 종류 내용" 한 줄씩 추가한다. logs/가 없으면 만든다. | 드라이버로 로그 개수·내용 확인. `tail -f logs/guardian.log`로 실시간 확인 |
| C6 | 금 | 버그 수정 | 전부 | — | 8장 체크리스트 |

**C3은 A0(명세 개정 PR)이 main에 병합된 뒤에 시작합니다.** 그 전에는 C2와 C4를 먼저 진행합니다.

C의 함수가 0을 반환하는 것은 "전송 성공"일 뿐 "승인"이 아닙니다. 승인 여부는 이벤트로 오는 결과로 판단합니다. PR 본문에 이 차이를 꼭 적어 주세요.

## 6. 일자별 일정

하루가 끝날 때 저녁 통합에서 "확인" 칸을 세 명이 같이 실행해 봅니다. 못 끝낸 작업은 다음 날로 넘기되, **금요일 기능 동결은 미루지 않습니다.**

| 날짜 | A 김민재 | B | C | 저녁 통합 확인 |
| --- | --- | --- | --- | --- |
| 11/23 (월) | A1 통합 PR (.gitignore에 logs/ 포함) | B2, B3 | C1, C2 착수 | main 빌드 경고 0. Shell 안에서 SIGTERM → rc 143. C 스텁 링크 |
| 11/24 (화) | A0 명세 개정 PR(오전), A2, A3, A4 착수 | B4, B5 착수, B7 문안 | C2, C4 착수 | 실제 Guardian 시작·종료. 스레드 2개. 고아 프로세스 없음. 범인 선택 흐름(대역) |
| 11/25 (수) | A4, A5, A6 | B5, B6, B7 문안 | C3, C4 단독 테스트 | 드라이버로 등록·해제 판정. 메모 뷰어 NOTE_CLOSED |
| 11/26 (목) | A7, A8, A9 | B7 데이터 넣기, B8 | C4 연동, C5 | 등록 → 해제 → 접근. 파일 변경 표시. **한 판 플레이 가능** |
| 11/27 (금) | A10 전체 테스트 | B9 버그 수정 | C6 버그 수정 | 8장 체크리스트 전부. 새 기능 없음 |

목요일까지 못 끝낸 항목은 금요일 오전까지만 받습니다. 그 뒤로는 제출 시각 전까지 테스트와 수정만 합니다.

## 7. 결정 사항 (11/23 확정)

순서표에는 아래 결정이 이미 반영돼 있습니다. §15 번호는 `interfaces.md`의 미정 항목입니다.

| 항목 | 결정 | 반영된 곳 |
| --- | --- | --- |
| 매일 저녁 통합 시각 | 22:00 | 2장, 6장 |
| C 준비 전 훅 임시 동작 | A7에서 실제 Guardian 연결로 대체됨 (이전: FAILED 반환 + "Guardian 미연결" 표시) | 3장 |
| 테스트 대역 | `tests/`에만 허용, 게임 빌드에는 포함하지 않음 | 3장 A3 |
| C4(inotify) 담당 | C가 그대로 맡음 | 5장 |
| 등록 명령 이름 (§15 #1) | `register <파일>` | B5 |
| 메모 뷰어 닫기 (§15 #2) | q, 하단에 "q: 닫기" 안내 | B6 |
| 증거가 아닌 파일 등록 (§15 #3) | 등록은 받고 Guardian이 즉시 "증거로 인정되지 않음"으로 판정, Shell에 한 줄 출력 | B5, C3 (§9.2 개정 필요) |
| stat 표시 시각 (§15 #4) | mtime만 | B3 |
| 수사 노트 (§15 #5) | HOME에서 Tab으로 열고 Tab으로 닫음 | A2 |
| Guardian 종료 대기 (§15 #7) | SHUTDOWN 후 2초, 넘으면 SIGKILL | C2 |
| Guardian 로그 (§15 #7) | `logs/guardian.log`, "[시각] 종류 내용" 한 줄 텍스트 | C5 |
| 타임라인 명령 | `timeline`(KST 시각순 목록) + `relate`(증거 관계) | B8 (§6.1 개정 필요) |
| 범인 선택 방식 | 용의자 목록에서 화살표 + Enter, "확실합니까?" 확인 | A3 |
| 엔딩 문구 | A가 구현하면서 작성 | A3 |
| 게임 내 시계 | 시작 11/14 14:00, E 상호작용마다 5분, 이동 제외 | A6 |
| 옷장 메모 문구 | story §7.6 초안으로 교체 | A6 |

**남은 할 일**

- [ ] A0 `interfaces.md` 개정 PR (A, 11/24 오전, B·C 검토 후 병합): §9.2 비증거 ID와 판정 응답, §6.1 `timeline`·`relate` 명령 추가, §15 #1~#5·#7을 위 결정으로 닫기. B5·C3·B8이 이 개정에 걸려 있으니 가장 먼저 합니다.
- [ ] C에게 착수 시점 확인: 가이드는 C1 오늘(11/23), C2 내일(11/24) 기준입니다. 어렵다면 바로 알려 달라고 합니다.
- [ ] `.gitignore`에 `logs/` 추가 (A1 PR에 포함)

## 8. 제출 전 최종 체크리스트

목요일 저녁에 한 번, 금요일 제출 전에 한 번 새로 clone한 저장소에서 확인합니다. 상세 항목은 `interfaces.md` §14.2를 따릅니다.

**빌드와 환경**

- [ ] 새로 clone한 저장소에서 `make` 경고 0 (Ubuntu 24.04 WSL2)
- [ ] `data/case01/Evidence`가 있고 Guardian이 정상 시작
- [ ] 공개 헤더 6개와 `interfaces.md` §2의 diff가 비어 있음

**시나리오**

- [ ] story §8.1의 1~17단계를 처음부터 끝까지 한 판 플레이
- [ ] 범인 오답 → 재도전 → 정답 → 엔딩 → 종료
- [ ] 증거 등록 → 해제 → Evidence 접근, Shell에 다시 들어가도 접근 유지
- [ ] 중복 등록, 잘못된 등록, 응답 타임아웃 처리
- [ ] Evidence 파일을 바깥에서 바꾸면 Shell에서 나온 뒤 표시
- [ ] `TZ=UTC`에서도 stat과 타임라인이 KST로 표시

**프로세스·스레드·종료**

- [ ] 게임 중 스레드 2개, Guardian 자식 프로세스 1개
- [ ] HOME과 Shell 안에서 각각 q, Ctrl+C, SIGTERM으로 정상 종료
- [ ] 게임을 SIGKILL해도 Guardian이 남지 않음(고아·좀비 없음)
- [ ] 종료 후 터미널이 깨지지 않음(ncurses 정리)
- [ ] 창 크기를 100×30 미만으로 줄였다 다시 늘려도 모든 화면이 복구됨

**제출**

- [ ] 모든 PR이 main에 병합됨, 남은 브랜치 없음
- [ ] A-01~A-26, B-01~B-38, C-01~C-34 각 항목이 어느 커밋에서 구현됐는지 표로 정리(보고서·개인 기여 증빙용)
