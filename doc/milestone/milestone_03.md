# Milestone 03: 계층형 레슨 선택(그룹·파라미터) 및 오디오 백킹트랙 동기화

> **목표:** 레슨이 많아져도 직관적으로 탐색할 수 있도록 **카테고리/그룹 → 세부 옵션 선택 UI**를 도입하고, 레슨 JSON에 연결된 **외부 오디오 파일(백킹트랙 WAV/MP3)을 첫 노트 오프셋 기준으로 정확히 동기화하여 자동 재생**합니다.

---

## 1. 세부 작업 범위

### 1.1 계층형 레슨 선택 화면 (`src/ui/LessonSelectScreen.h/.cpp`, `src/game/LessonCatalog.h/.cpp`)
기존 메인 화면의 1줄 순환 선택 바를 전용 **`LESSON_SELECT` 단계**로 확장합니다.

- **2~3단계 탐색 구조:**
  1. **1단계 — 레슨 그룹(카테고리) 선택:**
     - `기초 운지 (Chromatic / Finger Gym)`
     - `스케일 연습 (Major / Minor / Pentatonic)`
     - `코드 & 리듬 (Chord Strumming)` *(Milestone 04 연동)*
     - `실전 리프 & 곡 (Backing Track Lessons)`
  2. **2단계 — 레슨 항목 또는 파라미터 커스터마이징:**
     - **파라미터형 레슨(동적 생성):**
       - 예: `크로매틱 연습` 선택 시 → **시작 프렛 선택 (`1 ~ 12 프렛`)** → **진행 방향 (`상행` / `하행` / `상·하행`)** → **패턴 (`1-2-3-4` / `1-3-2-4` 등)** → **BPM 조절 (`60 ~ 140 BPM`)**.
       - 예: `스케일 연습` 선택 시 → **키(Key) 선택 (`C, G, D, A, E...`)** → **방향 (`상행` / `하행` / `상·하행`)** → **BPM**.
     - **정적 JSON 파일 레슨 (`assets/lessons/<category>/*.json`):**
       - 하위 디렉터리 또는 JSON의 `"category"` 필드로 자동 그룹핑.

### 1.2 레슨 JSON 스키마 확장 (백킹트랙 + 첫 노트 오프셋)
`assets/lessons/**/*.json`에 선택적 `"backingTrack"` 블록을 추가합니다.

```json
{
  "id": "blues_riff_a",
  "category": "실전 리프 & 곡",
  "title": "A Minor Blues Backing Track",
  "bpm": 90,
  "backingTrack": {
    "file": "assets/audio/a_minor_blues.wav",
    "firstNoteOffsetMs": 3250.0,
    "volume": 0.7
  },
  "notes": [
    { "string": 6, "fret": 5, "beats": 1.0 },
    { "string": 6, "fret": 8, "beats": 1.0 }
  ]
}
```

- **`firstNoteOffsetMs` 동기화 원리:**
  - 오디오 파일의 `0 ms`부터 재생을 시작할 때, 오디오 파일 내부에서 **첫 번째 악보 노트가 실제로 연주되어야 하는 시점(`firstNoteOffsetMs`)** 을 기록합니다.
  - 레슨의 `leadInMs`를 `backingTrack.firstNoteOffsetMs`와 일치시키면(또는 오디오 시작 지점을 `firstNoteOffsetMs - leadInMs`로 오프셋하면), **오디오 파일의 드럼/베이스 카운트인 직후 첫 노트와 악보의 첫 번째 음표가 정확히 1:1로 맞물립니다.**
  - 오디오 파일이 지정된 레슨은 `LESSON_ACTIVE` 진입 시 백킹트랙이 자동 재생되며, 가이드 신스는 기본 `OFF`(필요 시 수동 `ON` 가능)로 전환해 원곡/MR 감상을 방해하지 않도록 처리합니다.

### 1.3 경량 오디오 파일 디코더 및 재생 동기화 (`src/audio/BackingTrackPlayer.h/.cpp`)
- `SUPPORT_MODULE_RAUDIO OFF` 제약사항을 유지하면서, 헤더 온리 라이브러리(`dr_wav.h`, `dr_mp3.h`)를 `third_party/dr_libs/`에 추가.
- 레슨 로드 시 백킹트랙을 float PCM으로 메모리 디코딩하고, 출력 스트림 샘플레이트(`SynthAudio::sampleRate_`)로 사전 리샘플링하여 **오디오 콜백 스레드 내 디코딩/할당 제로** 유지.
- `AudioEngine::masterClockMs_` (또는 `SynthAudio` 출력 샘플 카운터)를 기준으로 재생 위치를 동기화하며, `ESC` 일시정지/재개/다시하기 시 백킹트랙도 즉시 정지·재개·되감기.
- HUD에 `[MR: ON/OFF]` 또는 볼륨 조절 컨트롤 추가.

---

## 2. 예상 변경 / 신규 파일
- `third_party/dr_libs/dr_wav.h`, `dr_mp3.h` (신규 헤더 온리 디코더)
- `src/game/LessonCatalog.h/.cpp` (신규 - 그룹/카테고리 분류 및 파라미터 기반 레슨 생성기)
- `src/audio/BackingTrackPlayer.h/.cpp` (신규 - PCM 메모리 버퍼 로드 및 `SynthAudio` 동기 재생)
- `src/ui/LessonSelectScreen.h/.cpp` (신규 - 계층형 레슨 선택 화면)
- `src/core/AppState.h` (`LESSON_SELECT` 상태 추가)
- `src/game/TabLesson.h/.cpp` (`category`, `backingTrack` 파싱 및 `firstNoteOffsetMs` 반영)
- `src/audio/SynthAudio.h/.cpp`, `src/ui/LessonScreen.cpp`, `src/main.cpp`

---

## 3. 완료 검증 기준 (Verification Checklist)
- [ ] `학습하기` 클릭 시 `그룹 선택 → 세부 옵션(예: 크로매틱 시작 프렛 + 상/하/상하행) → 학습 대기` 흐름이 자연스럽게 동작하는가?
- [ ] 크로매틱 연습에서 시작 프렛(예: 5프렛)과 하행/상하행을 선택했을 때 해당 프렛/방향의 정확한 타브·오선보와 목표 주파수가 생성되는가?
- [ ] `backingTrack`이 포함된 레슨 실행 시 오디오 파일이 자동 재생되고, `firstNoteOffsetMs` 지점에서 악보 첫 노트가 정확히 판정선을 통과하는가?
- [ ] 일시정지(`ESC`) / 계속하기 / 다시하기 시 백킹트랙 오디오와 악보 스크롤이 어긋나지 않고 동기화되는가?
