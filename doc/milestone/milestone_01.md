# Milestone 01: 사용자 프로필, 로컬 DB(SQLite) 및 판정 고도화

> **목표:** 이후 모든 기능(녹음 저장, 시간대별 리포트, 웹 관리자 화면)의 기반이 되는 **로컬 SQLite 데이터 계층 + 무인증 사용자 구분**을 구축하고, **판정 난이도 조절** 및 **음정/박자 정확도 분리 지표**를 도입합니다.

---

## 1. 추진 배경 및 선행 이유
- 녹음 파일 관리, 시간대별 정확도 추이 리포트, 최종 단계의 웹 관리자 대시보드가 모두 **동일한 사용자·세션·노트 로그 스키마**를 공유해야 합니다.
- 데이터 스키마와 음정/박자 분리 지표(`pitch_accuracy`, `timing_accuracy`)를 가장 먼저 확정해 두면, 이후 Milestone 02~05에서 스키마 마이그레이션이나 재작업 없이 기능을 쌓아 올릴 수 있습니다.

---

## 2. 세부 작업 범위

### 2.1 로컬 SQLite 데이터베이스 도입 (`src/storage/Database.h/.cpp`)
- `third_party/sqlite3/`(단일 C 파일 `sqlite3.c/.h` 아말감, 외부 서버 불필요)를 CMake 정적 라이브러리로 통합.
- DB 파일 경로: `data/guitar_trainer.db` (실행 시 자동 생성 및 테이블 초기화).
- **핵심 테이블 스키마:**
  - `users`: `id (PK)`, `name (UNIQUE)`, `created_at`, `last_active_at`
  - `sessions`: `id (PK)`, `user_id (FK)`, `lesson_id`, `lesson_title`, `difficulty`, `bpm`, `score`, `overall_accuracy`, `pitch_accuracy`, `timing_accuracy`, `max_combo`, `perfect_cnt`, `good_cnt`, `noisy_cnt`, `miss_cnt`, `avg_timing_error_ms`, `recording_path (nullable)`, `played_at`
  - `note_logs`: `id (PK)`, `session_id (FK)`, `note_index`, `expected_time_ms`, `expected_freq`, `detected_freq`, `pitch_error_cents`, `timing_error_ms`, `purity`, `judge_result`

### 2.2 무인증 사용자 프로필 관리 (`src/ui/UserSelectModal.h/.cpp`, `MainMenuScreen`)
- 별도 로그인/비밀번호 없이 간단한 **사용자 이름 입력으로 프로필 생성 및 전환**.
- 앱 실행 시 마지막 활성 사용자 자동 선택(사용자가 없으면 기본 생성 모달 표시), 메인 화면 상단에 현재 선택된 사용자 표시 및 `[사용자 전환]` 버튼 배치.
- 모든 레슨 종료 시 현재 선택된 `user_id` 기준으로 `sessions` + `note_logs`가 SQLite에 자동 기록됨.

### 2.3 판정 난이도 프리셋 (`src/core/AppState.h`, `SettingsScreen`, `JudgeEngine`)
- `DifficultyLevel` 열거형(`EASY`, `NORMAL`, `HARD`, `CUSTOM`) 도입 및 `config.json` 저장:

| 난이도 | PERFECT 윈도우 | GOOD(허용) 윈도우 | 음정 허용 오차 (`cents`) | 최소 배음 순수도 (`Purity`) |
| :--- | :---: | :---: | :---: | :---: |
| **EASY** | ±65 ms | ±130 ms | ±45 cents | 0.45 |
| **NORMAL (기본)** | ±40 ms | ±90 ms | ±30 cents | 0.60 |
| **HARD** | ±25 ms | ±60 ms | ±18 cents | 0.72 |
| **CUSTOM** | 사용자 지정 | 슬라이더 값 | 사용자 지정 | 사용자 지정 |

- `SettingsScreen` 및 학습 대기/메뉴 화면에서 난이도를 간편하게 전환 가능.

### 2.4 음정 정확도(Pitch) vs 박자 정확도(Timing) 분리 계산 (`JudgeEngine`, `ResultModal`)
- 기존에는 단일 종합 정확도만 제공했으나, 매 노트마다 아래 2가지 축을 독립 평가해 `note_logs` 및 `ResultModal`에 분리 표시:
  - **음정 정확도 (`Pitch Accuracy %`):** 각 노트의 `|pitch_error_cents|` 기준 점수(허용 오차 내 100%, 이탈 시 감점 / 오음 0%).
  - **박자 정확도 (`Timing Accuracy %`):** 각 노트의 `|timing_error_ms|` 기준 점수(`PERFECT` 구간 100%, `GOOD` 구간 비례 감점, `MISS` 0%).
- 결과 화면에서 `음정 정확도: 94.2% | 박자 정확도: 81.5%` 형태로 즉시 피드백 제공("음정은 정확한데 박자가 밀린다" vs "박자는 맞는데 프렛이 틀렸다" 구분 가능).

---

## 3. 예상 변경 / 신규 파일
- `third_party/sqlite3/sqlite3.c`, `sqlite3.h` 및 `CMakeLists.txt` 정적 타겟 추가
- `src/storage/Database.h/.cpp` (신규)
- `src/storage/UserRepository.h/.cpp`, `SessionRepository.h/.cpp` (신규)
- `src/ui/UserSelectModal.h/.cpp` (신규)
- `src/core/AppState.h`, `src/core/ConfigManager.cpp` (난이도 및 마지막 사용자 ID 저장)
- `src/game/JudgeEngine.h/.cpp` (난이도 파라미터, 음정/박자 정확도 분리 및 `NoteLog` 기록)
- `src/ui/MainMenuScreen.cpp`, `src/ui/SettingsScreen.cpp`, `src/ui/ResultModal.cpp`

---

## 4. 완료 검증 기준 (Verification Checklist)
- [ ] 인증 절차 없이 새 사용자 이름을 추가하고, A/B 사용자 간 전환 시 각자의 기록이 분리 저장되는가?
- [ ] `EASY` / `NORMAL` / `HARD` 난이도 변경 시 실제 판정 윈도우·음정 허용치·순수도 기준이 체감되게 달라지는가?
- [ ] 결과 화면(`ResultModal`)에 **음정 정확도(%)** 와 **박자 정확도(%)** 가 별도로 정확히 표시되는가?
- [ ] 레슨 완주 후 `data/guitar_trainer.db`에 `sessions` 및 `note_logs` 레코드가 정상 적재되는가?
- [ ] `RtAudio.h` 헤더 격리 및 오디오 콜백 스레드 무할당·무락 규칙이 깨지지 않았는가?
