# Milestone 05: 웹 기반 학습 결과 관리 및 모니터링 어드민 대시보드

> **목표:** 앞선 Milestone 01~04의 데스크톱 앱 기능이 모두 완성된 뒤, 로컬 SQLite DB(`data/guitar_trainer.db`)와 녹음 파일(`data/recordings/`), 레슨 JSON(`assets/lessons/`)을 통합 관리·모니터링할 수 있는 **로컬 웹 관리자 대시보드**를 구축합니다.

---

## 1. 아키텍처 개요
데스크톱 앱(C++)과 웹 관리자 앱이 **동일한 로컬 저장소(`data/` 및 `assets/lessons/`)를 공유**하는 구조입니다. (SQLite WAL 모드 활성화로 동시 읽기 안전성 확보)

```text
[GuitarTrainerPOC (C++ Desktop)] ──(Write/Read)──▶ data/guitar_trainer.db (SQLite WAL)
                                                   data/recordings/<user_id>/<session_id>.wav
                                                   assets/lessons/**/*.json
                                                          ▲
                                                          │ (Read / Manage)
[Web Admin Frontend (React/Vite)] ◀──(REST API)──▶ [Admin API Server (FastAPI or Node.js)]
```

---

## 2. 권장 기술 스택 (경량 로컬 실행)
- **Backend API (`admin/server/`):** Python **FastAPI** (표준 `sqlite3` 내장, 파일 스트리밍 Range 요청 지원) 또는 Node.js **Express/Hono**.
- **Frontend UI (`admin/web/`):** **React + TypeScript + Vite + TailwindCSS + Recharts** (차트 시각화).
- 별도 클라우드 인프라 없이 로컬 명령어 1회 실행(`npm run dev` 또는 `uvicorn`)으로 브라우저(`http://localhost:3000`)에서 즉시 접속.

---

## 3. 주요 기능 명세

### 3.1 사용자 관리 (User Management)
- 등록된 학습자 목록 조회(총 연습 횟수, 총 연습 시간, 최근 학습일, 평균 음정/박자 정확도).
- 신규 사용자 추가, 이름 수정, 사용자 삭제(연관 세션 및 녹음 파일 정리 옵션).

### 3.2 학습 현황 & 시간대별 정확도 모니터링 (Analytics Dashboard)
- **전체 / 사용자별 대시보드:**
  - 일별·시간대별(예: 오전/오후/야간 또는 세션 타임라인) **음정 정확도 vs 박자 정확도** 추이 라인 차트.
  - 난이도(`EASY`/`NORMAL`/`HARD`) 및 레슨 카테고리별 평균 점수·정확도 비교 바 차트.
  - **취약 구간 분석:** `note_logs` 집계를 통해 특정 줄/프렛/코드별 `MISS`·`NOISY` 비율 히트맵 및 평균 타이밍 편향(`FAST`/`SLOW ms`) 진단.

### 3.3 세션 상세 보기 및 녹음 WAV 웹 청취
- 특정 세션 클릭 시 노트별 타임라인 테이블(`기대 음/코드`, `감지 주파수/유사도`, `음정 오차 cents`, `박자 오차 ms`, `Purity`, `판정 결과`) 표시.
- **HTML5 오디오 플레이어 + 파형/마커 시각화:** `GET /api/recordings/{session_id}`(HTTP Range 지원)로 녹음 WAV를 브라우저에서 바로 재생하며 틀린 구간 점프 청취.
- 세션 데이터 CSV / JSON 리포트 내보내기.

### 3.4 레슨 데이터 관리 (Lesson CMS)
- `assets/lessons/**/*.json` 목록 조회, 웹 에디터에서 BPM·메타데이터·`backingTrack.firstNoteOffsetMs` 수정 및 새 레슨 JSON 등록/검증.

---

## 4. API 엔드포인트 초안

| Method | Endpoint | 설명 |
| :--- | :--- | :--- |
| `GET` | `/api/users` | 전체 사용자 및 요약 통계 조회 |
| `POST` / `DELETE` | `/api/users`, `/api/users/{id}` | 사용자 생성 / 삭제 |
| `GET` | `/api/users/{id}/analytics` | 시간대별 음정·박자 정확도 추이, 취약 노트/코드 통계 |
| `GET` | `/api/sessions` | 필터링(사용자, 레슨, 기간, 난이도)된 세션 목록 |
| `GET` | `/api/sessions/{id}` | 세션 상세 + 전체 `note_logs` 조회 |
| `GET` | `/api/recordings/{session_id}` | 녹음 WAV 파일 스트리밍 (`Accept-Ranges: bytes`) |
| `GET` / `POST` / `PUT` | `/api/lessons` | `assets/lessons/` JSON 목록 조회·추가·수정 |

---

## 5. 완료 검증 기준 (Verification Checklist)
- [ ] 데스크톱 앱에서 학습을 완료한 직후 웹 관리자 대시보드를 새로고침하면 신규 세션과 `note_logs`가 즉시 반영되는가?
- [ ] 사용자별 시간대별 음정/박자 정확도 그래프와 취약 노트/코드 통계가 정상 렌더링되는가?
- [ ] 웹 브라우저에서 데스크톱 앱이 녹음한 WAV 파일을 구간 탐색(시크) 포함해 정상 청취할 수 있는가?
- [ ] 웹 관리자에서 추가/수정한 레슨 JSON이 데스크톱 앱의 `LessonSelectScreen`에 정상 반영되는가?
