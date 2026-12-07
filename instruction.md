# 개발 현황 및 단계별 작업 지시서 (`instruction.md`)

## 1. 현재 개발 현황 (Current Status)

### 완료된 항목 (Milestone 1 ~ 5 완료)
* **빌드 환경 (`CMakeLists.txt`):**
  * CMake 4.5.1 환경에서 `RtAudio 6.0.1` + `Raylib 5.5` + `rlImGui` + `KissFFT` 통합 빌드 완료.
  * `CMAKE_POLICY_VERSION_MINIMUM 3.5`, `RTAUDIO_TARGETNAME_UNINSTALL` 충돌 해결 및 `kissfft` OpenMP 비활성화(`-U_OPENMP`) 적용 완료.
* **오디오 캡처 및 신스/모니터 출력 (`src/audio/AudioEngine.*`, `src/audio/SynthAudio.*`):**
  * 가용 오디오 API 조회/전환, `getStreamSampleRate()` 하드웨어 샘플레이트 동기화, Lock-free SPSC 링 버퍼(`2048` samples) 구현.
  * `SynthAudio`: `RtAudio` 기본 출력 장치 기반 8보이스 가이드 신스 사운드 + 입출력 클럭 불일치를 보정하는 적응형 리샘플링 기반 실시간 기타 모니터링(소프트 클립·4.5kHz 캐비닛 필터) 구현.
* **실시간 DSP 분석 및 튜너 (`src/audio/AudioAnalyzer.*`, `src/game/Tuner.*`):**
  * **MPM(NSDF) + 0.1샘플 서브샘플 보간** 기반 피치 검출(`70Hz ~ 1200Hz`), `KissFFT` 배음 순수도(`Purity`) 및 옥타브 보정, O(1) 콜백 어택(`isOnset`) 감지 구현.
  * 표준 EADGBE 6현 튜너 및 `~8.3 Hz` 평균화 게이지/수치 표시 구현.
* **상태 머신, 외부 레슨 데이터, 판정 엔진, UI (`src/core/*`, `src/game/*`, `src/ui/*`):**
  * `AppState` 상태 머신 및 `ConfigManager`(`config.json` 저장/로드) 구현.
  * `TabLesson`: `assets/lessons/*.json` 외부 레슨 파일 스캔(`scanLessons`) 및 파싱(`loadFromFile`) 지원(미존재 시 내장 레슨 폴백).
  * `JudgeEngine`: 첫 음 자동 시작 트리거, `20ms` 어택 안정화 후 `±30 cents` 음정·순수도·타이밍(`PERFECT`/`GOOD`/`NOISY`/`MISS`) 판정, `FAST`/`SLOW` 평균 타이밍 오차 산출 구현.
  * `SettingsScreen`: 좌측 EADGBE 튜너 게이지 + 우측 오디오 장치(실시간 재조회/자동 선택 유지)·싱크 오프셋(`-200~+200ms`)·판정 윈도우(`30~100ms`)·실시간 파형 뷰 구현.
  * `MainMenuScreen`: 픽셀아트 재즈마스터 배경(`assets/images/menu_bg.png`), 한글 폰트, 동적 레슨 목록 선택 및 3개 메뉴 버튼 구현.
  * `LessonScreen` & `ResultModal`: 상단 BPM 연동 무대 & 4프레임 기타리스트 애니메이션 + 하단 40% 악보(오선보 1/3 + 타브 2/3) + `Guitar`/`Synth` 토글 + 리듬게임 스타일 싱크 조절(`-5`/`+5`/`AutoSync`) + 결과 요약 모달([ResultModal.h/.cpp](src/ui/ResultModal.h)) 구현.

### 기존 코드 수정 시 주의사항
* `src/main.cpp`의 **오디오 장치 목록 실시간 갱신 및 신규 장치 자동 선택 로직**은 이후 `SettingsScreen`으로 리팩토링할 때 반드시 그대로 이관해야 합니다.
* 오디오 콜백(`AudioEngine::processInput`) 내부에서는 동적 메모리 할당(`new`, `std::vector::push_back`), 뮤텍스 락, 파일/콘솔 I/O를 절대 수행하지 않습니다.

---

## 2. 단계별 작업 절차 및 검증 기준

### [Step 1 / Milestone 2] DSP 분석기 및 설정/튜닝 화면(3번 화면) 구현 (완료)

#### 작업 절차
1. **실시간 DSP 분석 모듈 구현 (`src/audio/AudioAnalyzer.h/.cpp`):**
   * `AudioEngine::processInput`에서 전달받는 오디오 프레임(또는 내부 슬라이딩 윈도우 버퍼 2048 samples)을 분석하여 `AudioAnalysisResult` 구조체(`detectedFreq`, `confidence`, `purity`, `isOnset`, `rms`)를 `std::atomic`으로 갱신.
   * **피치 검출:** YIN 또는 MPM 알고리즘으로 $f_0$ 검출 (기타 유효 대역 `70Hz ~ 1200Hz` 필터링).
   * **배음 순수도 및 옥타브 보정:** `KissFFT`(`kiss_fftr`)로 크기 스펙트럼을 계산하고 목표 주파수(또는 검출된 $f_0$) 배음 에너지 비율(`Purity`) 산출.
   * **어택 감지:** 프레임 간 RMS 에너지 증가율 임계값 기반 `isOnset` 트리거 구현.
2. **튜너 로직 구현 (`src/game/Tuner.h/.cpp`):**
   * 표준 6현 주파수 테이블 정의: `E2(82.41)`, `A2(110.00)`, `D3(146.83)`, `G3(196.00)`, `B3(246.94)`, `E4(329.63)`.
   * 입력 주파수로부터 가장 가까운 현 인덱스, 음이름, 오차(`cents = 1200 * log2(f / f_target)`) 계산.
3. **설정 저장/로드 (`src/core/AppState.h`, `src/core/ConfigManager.h/.cpp`):**
   * `AppSettings` 구조체(선택 API, 장치명, 입력 채널, 샘플레이트, 버퍼 크기, 입력 게인, 싱크 오프셋 ms, 판정 윈도우 ms) 정의 및 로컬 파일(`config.json` 또는 key-value 파일) 저장/로드.
4. **3번 화면 구현 (`src/ui/SettingsScreen.h/.cpp`):**
   * 좌측: 6개 현 시각화 라인 + `±50 cents` 튜너 게이지 바늘(`±5 cents` 이내 녹색 강조).
   * 우측: 기존 `main.cpp`의 오디오 장치 설정(동적 갱신 포함) + 오디오 싱크 오프셋(`-200ms ~ +200ms`) + 판정 허용 범위(`30ms ~ 100ms`) 슬라이더 + 실시간 파형/레벨 미터.

#### 완료 후 확인 사항 (Verification Checklist)
* [x] 빌드 오류 없이 컴파일되는가?
* [x] 기타 6번 줄~1번 줄 개방현을 튕겼을 때 감지된 음이름과 주파수(Hz)가 정확히 표시되는가?
* [x] 튜닝 페그를 돌릴 때 게이지 바늘이 `-50 ~ +50 cents` 범위에서 부드럽게 움직이고 `±5 cents` 이내에서 녹색으로 점등되는가?
* [x] 싱크 오프셋 및 오디오 장치를 변경한 뒤 앱을 종료 후 재실행했을 때 설정값이 유지되는가?

---

### [Step 2 / Milestone 3] 상태 머신, 메인 화면(1번) 및 악보 스크롤 엔진(2번) 구현 (완료)

#### 작업 절차
1. **앱 상태 머신 전환 (`src/main.cpp`):**
   * `MAIN_MENU`, `SETTINGS_TUNING`, `LESSON_WAIT`, `LESSON_ACTIVE`, `LESSON_RESULT` 상태 분기 구조로 `main.cpp` 정리.
2. **1번 화면 구현 (`src/ui/MainMenuScreen.h/.cpp`):**
   * 배경 렌더링(`assets/images/` 이미지가 있으면 로드, 없으면 코드 기반 벡터/그라데이션 일렉 기타·앰프 배경 드로잉으로 폴백 처리).
   * 한글 폰트 로드(`assets/fonts/` 폰트 탐색, 없으면 기본 폰트 폴백) 및 `학습하기`, `설정하기`, `종료하기` 버튼 클릭 이벤트 연결.
3. **악보 데이터 모델 (`src/game/TabLesson.h/.cpp`):**
   * `NoteEvent` 구조체(`timeMs`, `durationMs`, `stringIdx(0~5)`, `fret`, `midiNote`, `targetFreq`, `judgeResult`).
   * POC 기본 레슨 2종 내장 생성기 구현: ① 크로매틱 연습 (6번~1번 줄 1~4프렛), ② C Major 스케일.
4. **2번 화면 렌더링 (`src/ui/LessonScreen.h/.cpp`):**
   * 좌측 20% 지점에 수직 판정선 배치.
   * 마스터 오디오 클럭(`masterClockMs - lessonStartClockMs`)을 기준으로 상단 5선보 음표와 하단 6줄 타브 프렛 숫자를 우측에서 좌측으로 X축 1:1 동기 스크롤.
   * 최하단 진척도 바(`0% ~ 100%`) 렌더링.

#### 완료 후 확인 사항 (Verification Checklist)
* [x] `메인 화면` → `설정하기` → `메인 화면` → `학습하기` 화면 전환이 마우스 클릭으로 정상 동작하는가?
* [x] 상단 오선보의 음표와 하단 타브악보의 프렛 숫자가 수직선상에서 정확히 일치한 상태로 판정선을 향해 스크롤되는가?
* [x] 스크롤 중 프레임 드랍(60fps 미만 저하)이나 떨림 없이 부드럽게 이동하는가?

---

### [Step 3 / Milestone 4] 실시간 연주 판정 및 피드백 루프 완성 (완료)

#### 작업 절차
1. **첫 음 자동 시작 트리거 (`LESSON_WAIT` → `LESSON_ACTIVE`):**
   * `LESSON_WAIT` 상태에서 중앙 안내 메시지 표시.
   * 사용자가 `[학습 시작]` 버튼을 누르거나, 악보 첫 번째 노트의 `targetFreq`와 일치하는 기타 소리(`|cents| <= 30`, `isOnset == true`)가 감지되는 즉시 `lessonStartClockMs`를 기록하고 스크롤 시작.
2. **판정 엔진 구현 (`src/game/JudgeEngine.h/.cpp`):**
   * 오디오 클럭에 `syncOffsetMs`를 적용해 판정선 통과 노트의 시간 오차 계산.
   * `AudioAnalyzer`의 피치, `isOnset`, `purity`를 종합하여 `PERFECT` / `GOOD` / `NOISY` / `MISS` 판정 수행.
3. **시각 피드백 및 콤보 연출 (`LessonScreen.cpp`):**
   * 판정선 주변 타격 이펙트, 판정 텍스트(`PERFECT!`, `GOOD!`, `NOISY!`, `MISS`), 연속 콤보 카운터 표시.
   * 판정 완료된 타브 노트의 색상 변경(성공: 녹색, 잡음 혼입: 주황색, 미스: 적색).

#### 완료 후 확인 사항 (Verification Checklist)
* [x] `LESSON_WAIT` 화면에서 첫 음을 튕기는 즉시 악보 스크롤이 시작되는가?
* [x] 정박에 정확한 프렛을 치면 `PERFECT`, 박자가 약간 밀리면 `GOOD`, 다른 줄을 함께 건드려 잡음이 섞이면 `NOISY`, 안 치고 지나가면 `MISS`가 출력되는가?
* [x] `SettingsScreen`에서 변경한 `Sync Offset`과 `Judgment Window` 값이 실제 판정 타이밍에 반영되는가?

---

### [Step 4 / Milestone 5] 학습 결과 요약 화면 및 실기 캘리브레이션 (완료)

#### 작업 절차
1. **결과 화면 구현 (`src/ui/ResultModal.h/.cpp`):**
   * 모든 노트 종료 시 `LESSON_RESULT` 상태로 전환.
   * 총점, 정확도(%), 판정별 개수(`PERFECT` / `GOOD` / `NOISY` / `MISS`), 평균 타이밍 오차(`ms`, 빠름/느림 표기) 및 `Sync Offset 자동 보정` 표시.
   * `[다시 학습]` 및 `[메인으로]` 버튼 동작 연결.
2. **실기 캘리브레이션:**
   * 실제 일렉 기타 연주 테스트를 통해 `AudioAnalyzer`의 어택 민감도(`kOnsetMinRms = 0.006f`, `kOnsetDeltaThreshold = 0.005f`), MPM 피치 임계값(`0.70f`), 어택 안정화 지연(`20ms`) 및 배음 순수도 임계값(`0.60`) 조정 완료.

#### 완료 후 확인 사항 (Verification Checklist)
* [x] `실행 → 설정/튜닝 → 학습 시작(첫 음 트리거) → 악보 완주 → 결과 확인 → 다시 학습` 전체 사이클이 끊김 없이 동작하는가?

