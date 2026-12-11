# Milestone 04: 다성(코드) 판정 엔진(CQT/Chroma) 및 판정 연동 픽셀아트 이펙트

> **목표:** 단음(1줄)을 넘어 **여러 줄을 동시에 스트럼하는 코드(Chord)를 프렛 위치/보이싱과 무관하게 판정**하는 CQT/크로마 분석 엔진을 구축하고, **판정 결과에 반응하는 다채로운 픽셀아트 이펙트·애니메이션**을 완성합니다.

---

## 1. 세부 작업 범위

### 1.1 CQT & 12-Bin 크로마(Chroma) 코드 분석기 (`src/audio/ChordAnalyzer.h/.cpp`)
단음용 MPM(NSDF)은 다성 화음에서 단일 $f_0$만 찾으므로, 코드 노트 구간에서는 **CQT(Constant-Q Transform) + 크로마 벡터 분석**을 병행합니다.

- **알고리즘 파이프라인 (60fps 렌더/분석 경로, 오디오 콜백 부하 0):**
  1. **고해상도 버퍼 확보:** 코드 분석용 `4096`샘플 윈도우(44.1kHz 기준 약 92.8ms, 저음역 반음 해상도 확보)에 Hann 윈도우 적용.
  2. **CQT 필터뱅크 (로그 주파수 대역):**
     - 기타 음역 `E2 (MIDI 40) ~ E6 (MIDI 88)` 총 49개 반음 빈(또는 옥타브당 12빈/24빈)에 대해 초기화 시점에 **CQT 복소 커널(또는 Sparse FFT-domain CQT 커널)** 을 사전 계산.
     - `KissFFT` 4096-point 결과에 희소 행렬 곱으로 초고속 CQT 크기 스펙트럼 산출.
  3. **12-Bin 크로마 벡터 폴딩 (`Chroma[0..11]`):**
     - 옥타브를 무시하고 동일 음이름(`C, C#, D, ..., B`)끼리 에너지를 합산하고 L2 정규화.
     - **보이싱 불변성(Voicing Invariance):** 오픈 C코드(`x32010`), 바레 C코드(`x35553`), 하이 포지션 트라이어드 어느 위치에서 쳐도 `C, E, G` 크로마 빈에 에너지가 집중되므로 동일한 `C Major` 코드로 판정!
  4. **코드 템플릿 매칭 (Cosine Similarity):**
     - 코드 사전 정의: `Major(0,4,7)`, `Minor(0,3,7)`, `7th(0,4,7,10)`, `Maj7(0,4,7,11)`, `m7(0,3,7,10)`, `5(Power: 0,7)`, `sus4(0,5,7)` 등 12개 근음 × 코드 타입 템플릿.
     - 입력 크로마 벡터와 목표 코드 템플릿의 **코사인 유사도**(`score >= 0.78`, 난이도별 조정) 및 **비구성음(잡음/오음) 에너지 비율** 검사로 `PERFECT` / `GOOD` / `NOISY` / `MISS` 판정.

### 1.2 다성 코드 레슨 스키마 및 악보 렌더링 (`TabLesson`, `JudgeEngine`, `LessonScreen`)
- `NoteEvent` 확장:
  - `EventType` (`SINGLE_NOTE` | `CHORD`)
  - `std::string chordName` (예: `"C"`, `"Am"`, `"G7"`, `"F"`)
  - `std::array<int, 6> chordFrets` (시각 가이드용, `-1`은 뮤트 `x`) — 단, **판정은 보이싱 프렛이 아니라 `chordName`의 크로마 구성음 기준**으로 수행!
- **오선보/타브 렌더링:**
  - 코드 이벤트는 오선보 상단에 코드 심볼(`C`, `Am`, `G7`)과 화음 음표를, 타브악보에는 수직으로 정렬된 다중 프렛 숫자(또는 스트럼 화살표)를 표시.
- 샘플 코드 스트럼 레슨 추가: `assets/lessons/chords/01_open_chords_c_g_am_f.json`.

### 1.3 판정 결과 연동 픽셀아트 이펙트 & 캐릭터 리액션 (`LessonScreen`, `assets/images/`)
- 현재 4프레임 반복 스트럼만 있는 픽셀아트 무대에 **판정 상태별 동적 리액션 & 파티클 이펙트**를 연동:
  - **`PERFECT!`:** 기타리스트 파워 스트럼/점프 포즈 + 판정선·기타 주변 **황금/시안 픽셀 스파크 폭발** + 무대 조명 플래시 + 콤보 상승 시 앰프 이퀄라이저 과열 연출.
  - **`GOOD!`:** 시안/그린 **픽셀 음표(`♪`, `♫`) 파티클**이 기타에서 떠올라 사라지는 연출.
  - **`NOISY!`:** 주황색 **지직거리는 픽셀 노이즈/번개 이펙트** + 캐릭터 땀방울 표정.
  - **`MISS`:** 적색 **끊어진 줄/X 픽셀 이펙트** + 캐릭터 당황/흔들림(화면 미세 셰이크).
- 외부 픽셀아트 스프라이트 시트(`assets/images/effects_sheet.png`, `guitarist_states.png`) 로드 지원 + 미존재 시 코드 기반 픽셀아트 폴백 유지.

---

## 2. 예상 변경 / 신규 파일
- `src/audio/ChordAnalyzer.h/.cpp` (신규 - 사전 계산 CQT 커널 + 12-Bin Chroma + 템플릿 매칭)
- `src/game/ChordDictionary.h/.cpp` (신규 - 12근음 × 코드 타입 템플릿 정의)
- `src/ui/PixelEffects.h/.cpp` (신규 - 판정별 픽셀 파티클·이펙트 시스템)
- `src/audio/AudioEngine.h/.cpp` (4096샘플 스냅샷 버퍼 확장)
- `src/game/TabLesson.h/.cpp`, `src/game/JudgeEngine.h/.cpp` (코드 이벤트 파싱 및 크로마 판정 분기)
- `src/ui/LessonScreen.cpp` (코드 심볼·화음 렌더링 및 판정별 픽셀 리액션 연동)
- `assets/lessons/chords/01_open_chords_c_g_am_f.json` (신규 샘플 코드 레슨)

---

## 3. 완료 검증 기준 (Verification Checklist)
- [ ] `C Major` 코드 목표 시 오픈 포지션(`x32010`)과 3프렛 바레 코드(`x35553`) 어느 쪽을 쳐도 정상적으로 `PERFECT`/`GOOD` 판정이 나오는가?
- [ ] `C Major` 목표 시 `C Minor`나 `G Major` 등 다른 코드를 치면 오음으로 걸러져 `MISS` 처리되는가?
- [ ] `PERFECT` / `GOOD` / `NOISY` / `MISS` 각 판정마다 상단 픽셀아트 무대와 기타리스트에 서로 다른 이펙트와 리액션이 선명하게 출력되는가?
- [ ] 4096-pt CQT/Chroma 연산이 60fps 렌더링 프레임 드랍을 일으키지 않는가?
