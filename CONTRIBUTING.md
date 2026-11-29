# CASE_ZERO 팀 개발 규칙

시스템프로그래밍 팀 프로젝트. C, ncurses, pthread, Ubuntu 24.04 WSL2.

## 문서

- `docs/interfaces.md`: 승인된 모듈 간 계약. 공개 헤더, IPC, 종료 순서.
- `docs/story.md`: 승인된 게임 내용, 문구, 플레이 흐름.
- `docs/development.md`: 요구사항, 역할, 기능 ID.
- `docs/contributions.md`: 기능 ID별 담당자와 구현 PR.

`interfaces.md`는 모듈 간 계약, `story.md`는 게임 내용과 플레이 흐름의 최종 기준이다. 두 문서 사이에 모순이 있으면 임의로 해석하지 않고 팀에 알린다.

## 담당 파일

각자 자기 영역만 고친다. 다른 사람의 파일을 고쳐야 하면 먼저 담당자와 협의한다.

| 역할 | 담당 | 맡는 파일 |
| --- | --- | --- |
| A. Game / UI / 통합 / 감시 스레드 | 김민재 | `src/game/`, `Makefile`, `.gitignore`, `README.md`, `docs/` |
| B. Shell / Filesystem / Forensics / 증거 | 김도연 | `src/shell/`, `src/filesystem/`, `src/evidence/`, `src/timeline/`, `data/case01/` |
| C. Guardian / IPC / inotify / 보안 정책 | 이은호 | `src/guardian/` |
| 공동 | 전원 | `tests/` 아래 각자의 하위 폴더 (`tests/a`, `tests/b`, `tests/guardian`) |

## 브랜치와 커밋

- 최신 main에서 브랜치를 만든다. 브랜치 이름은 `feat/<주제>`(문서 작업은 `docs/<주제>`)로 한다.
- 커밋 메시지는 `feat`/`fix`/`test`/`docs`/`chore` 접두어와 한글 설명으로 쓴다. 예: `fix: 루트에서 ls를 다시 하면 빈 목록이 나오는 문제 수정`
- main에 직접 push하지 않는다. 모든 변경은 PR로 올리고, 연결되는 담당자의 리뷰를 거쳐 병합한다.
- 커밋되지 않은 변경을 덮어쓰거나 버리지 않는다(`git checkout --`, `git reset --hard`, `git stash drop` 등).

## PR 전 확인

- 최신 main 위에서 `make` 경고 0
- 공개 헤더와 `interfaces.md` §2의 diff가 비어 있음
- 자기 테스트(`tests/`) 통과, 직접 실행해 봄
- PR 본문에 연결하는 사람이 알아야 할 것: 반환값 의미, 아직 스텁인 함수, 제약

## 지켜야 할 것

- 공개 헤더(`interfaces.md` §2)의 시그니처는 바꾸지 않는다. 헤더는 §2와 바이트 단위로 같아야 한다.
- 다른 모듈의 내부 구현이나 API를 협의 없이 바꾸지 않는다.
- 새 라이브러리나 외부 의존성은 팀 합의 없이 추가하지 않는다.

## 코드 작성 원칙

- 메모리, fd, 스레드, 자식 프로세스 같은 자원은 오류 경로를 포함한 모든 경로에서 정리한다.
- 파일과 IPC 호출은 반환값을 확인하고 오류를 명시적으로 처리한다. 오류를 무시하고 넘어가지 않는다.
