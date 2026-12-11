# Milestone 00: Guitar Trainer POC 완료 내역 정리

> **상태:** 완료 (POC 종료 시점 기준선)  
> **기준일:** 2026-12-11

본 문서는 `guitar-trainer-poc` 프로젝트의 POC 단계(기존 Milestone 1~5)에서 구현·검증 완료된 전체 아키텍처, 모듈 구조, 핵심 알고리즘 및 기술적 제약사항을 정리한 기준 문서입니다. 이후 확장 개발(`milestone_01.md` ~ `milestone_05.md`)은 본 문서를 베이스라인으로 진행합니다.

---

## 1. 기술 스택 및 필수 빌드 규칙 (유지 필수)

| 계층 | 기술 / 라이브러리 | 규격 | 역할 |
| :--- | :--- | :--- | :--- |
| **언어 / 빌드** | C++17 / CMake | CMake 3.20+ (4.x 호환) | 단일 프로세스 내 저지연 오디오-렌더링 통합 |
| **오디오 I/O** | RtAudio | v6.0.1 | CoreAudio/ASIO/WASAPI 입력 캡처 및 신스·모니터 출력 |
| **DSP 분석** | MPM(NSDF) + KissFFT | C++ 자체 구현 + KissFFT v131 | 실시간 $f_0$ 검출(0.1샘플 서브샘플 보간), 배음 순수도, 어택 감지 |
| **그래픽 / UI** | Raylib + rlImGui | Raylib v5.5 (`raudio` OFF), ImGui v1.90+ | 60fps 메인/학습/튜너/결과 UI 및 오디오 설정 패널 |

### 절대 유지해야 할 빌드·스레드 규칙
1. **CMake 4.x 호환 및 로드 순서 ([CMakeLists.txt](../../CMakeLists.txt)):**
   - `CMAKE_POLICY_VERSION_MINIMUM 3.5` 선언 유지.
   - `RtAudio` → `Raylib 5.5` 순서로 `FetchContent_MakeAvailable` 실행, `RTAUDIO_TARGETNAME_UNINSTALL "rtaudio_uninstall"` 분리.
   - `SUPPORT_MODULE_RAUDIO OFF` 유지 및 `InitAudioDevice()` 호출 금지.
   - `kissfft` 타겟에 `-U_OPENMP` 적용(환경 변수 `-fopenmp` 링크 충돌 및 오디오 스레드 스레딩 방지).
2. **헤더 격리 (Win32 매크로 충돌 방지):**
   - `RtAudio.h`는 절대 `.h` 파일에 include하지 않고 전방 선언 후 `.cpp`(`AudioEngine.cpp`, `SynthAudio.cpp`) 내부에서만 include.
3. **실시간 오디오 스레드 안전성:**
   - `AudioEngine::processInput`, `AudioAnalyzer::updateOnset`, `SynthAudio::renderAudio` 내부에서 동적 메모리 할당(`new`, `push_back`), 뮤텍스 락, 파일/콘솔 I/O 금지.

---

## 2. 프로젝트 디렉터리 및 모듈 구조

```text
guitar-trainer-poc/
├── CMakeLists.txt
├── config.json                      # 로컬 오디오/싱크/판정 윈도우 설정
├── assets/
│   ├── application_sample_img.png   # 초기 UI 레퍼런스
│   ├── images/
│   │   └── menu_bg.png              # 1280x720 픽셀아트 가로 재즈마스터 배경
│   └── lessons/
│       ├── 01_chromatic.json        # 크로매틱 연습 레슨 데이터
│       └── 02_c_major_scale.json    # C Major 스케일 레슨 데이터
└── src/
    ├── main.cpp                     # 상태 머신, 한글 폰트 로더, 앱 생명주기
    ├── core/
    │   ├── AppState.h               # AppState 열거형, AppSettings 구조체
    │   ├── ConfigManager.h/.cpp     # config.json 저장/로드
    │   └── JsonLite.h               # 경량 공통 JSON 문자열/숫자 파서
    ├── audio/
    │   ├── AudioEngine.h/.cpp       # RtAudio 입력, 마스터 클럭, SPSC 링 버퍼
    │   ├── AudioAnalyzer.h/.cpp     # MPM(NSDF) 피치, KissFFT Purity, Onset 감지
    │   └── SynthAudio.h/.cpp        # 8보이스 가이드 신스 + 적응형 리샘플링 기타 모니터
    ├── game/
    │   ├── Tuner.h/.cpp             # EADGBE 표준 6현 튜너 및 cents 오차 계산
    │   ├── TabLesson.h/.cpp         # NoteEvent/TabLesson 모델, 외부 JSON 스캔/로더
    │   └── JudgeEngine.h/.cpp       # 실시간 판정(PERFECT/GOOD/NOISY/MISS), FAST/SLOW
    └── ui/
        ├── UiHelpers.h              # 공통 버튼/중앙 정렬 텍스트 렌더링 헬퍼
        ├── MainMenuScreen.h/.cpp    # 1번 화면 (픽셀아트 배경, 동적 레슨 선택, 3버튼)
        ├── SettingsScreen.h/.cpp    # 3번 화면 (EADGBE 튜너 + 오디오/싱크 설정 + 파형)
        ├── LessonScreen.h/.cpp      # 2번 화면 (BPM 무대 뷰 + 40% 악보 + HUD 싱크 조절)
        └── ResultModal.h/.cpp       # 학습 결과 요약 및 원클릭 Sync 자동 보정
```

---

## 3. POC 핵심 구현 상세

### 3.1 오디오 입출력 및 모니터링 (`AudioEngine`, `SynthAudio`)
- **입력 캡처 (`AudioEngine`):**
  - 가용 API(CoreAudio/ASIO/WASAPI) 조회·전환, `openStream` 직후 `getStreamSampleRate()`로 실제 하드웨어 샘플레이트 동기화, `options.flags = 0`으로 설정 버퍼(`64~512`) 존중.
  - 선택 모노 채널 추출 + 소프트웨어 게인 적용 + RMS/Peak + 누적 샘플 기반 마스터 클럭(`masterClockMs_`) 갱신.
  - 2048샘플 Lock-free SPSC 링 버퍼 제공.
- **가이드 신스 & 실시간 기타 모니터링 (`SynthAudio`):**
  - RtAudio 기본 출력 장치 기반 8보이스 폴리포닉 플럭드 신스(기본음 + 2·3배음 감쇠 엔벨로프).
  - 입·출력 장치 간 서로 다른 샘플레이트/하드웨어 클럭(예: Scarlett 44.1kHz vs 이어폰 48kHz) 불일치로 인한 끊김을 막기 위해 **적응형 리샘플링 + 768샘플 지터 버퍼 PLL 보정** 적용.
  - 모니터 신호에 `tanh` 소프트 클리핑 + `4.5kHz` 1-pole 캐비닛 로우패스 필터를 적용해 이어폰에서도 따뜻한 클린 앰프 톤으로 청취 가능.

### 3.2 실시간 DSP 분석 및 튜너 (`AudioAnalyzer`, `Tuner`)
- **피치 검출 (MPM / NSDF):**
  - 오디오 콜백 과부하(프레임 드롭)를 막기 위해 콜백에서는 O(1) 어택(`updateOnset`)만 수행하고, 60fps 렌더 루프에서 최신 `2048`샘플 스냅샷에 대해 DC 제거 후 **MPM(NSDF)** 수행(`70 Hz ~ 1200 Hz`).
  - 정수 피크(`bestTau`) 주변 `±1.0` 구간을 **`0.1`샘플 단위(21단계) 선형 보간 재탐색 + 포물선 보간**하여 1~2 cents 수준 정밀도 확보.
  - `±35 cents` 이내 안정 구간에서 경량 평활화(`0.45 * prev + 0.55 * current`) 적용.
- **배음 순수도 (`Purity`) 및 옥타브 보정:**
  - `KissFFT`(`kiss_fftr`)로 파워 스펙트럼 산출. `f0 > 150 Hz`에서 `f0/2` 에너지가 `0.85 * E(f0)` 초과 시 옥타브 하향 보정.
  - `Purity = sum_{k=1..6} E(k * f0) / E_total (50~5000 Hz)` 산출로 타 현 공명·잡음(뮤트 실패) 구분.
- **어택 감지 (`Onset`):**
  - `kOnsetMinRms = 0.006f`, `kOnsetDeltaThreshold = 0.005f`, `kOnsetRatioThreshold = 1.55f`, 불응기 `60ms`, 홀드 `65ms`.
- **EADGBE 튜너 (`Tuner` & `SettingsScreen`):**
  - `E2(82.41)`, `A2(110.00)`, `D3(146.83)`, `G3(196.00)`, `B3(246.94)`, `E4(329.63)` 매핑, `±5 cents` 이내 녹색 점등.
  - 가독성을 위해 튜너 수치·활성 현 인디케이터를 `~8.3 Hz`(`0.12s` 평균화)로 안정화하고 게이지 바늘을 부드럽게 보간.

### 3.3 외부 레슨 데이터, 판정 엔진 및 UI (`TabLesson`, `JudgeEngine`, `Screens`)
- **외부 레슨 데이터 (`assets/lessons/*.json`):**
  - `TabLesson::scanLessons("assets/lessons")`로 JSON 파일을 자동 스캔하고 `title`, `subtitle`, `bpm`, `notes(string, fret, beats)`를 파싱.
  - 모든 레슨에 정확한 1마디 4박자 카운트인(`leadInMs = 4.0 * beatMs`)을 자동 배치해 첫 음과 메트로놈·애니메이션·신스 박자를 1:1 정렬.
- **실시간 판정 (`JudgeEngine`):**
  - 대기 상태(`LESSON_WAIT`)에서 첫 번째 음정(`±35 cents`) + 어택 감지 시 즉시 `LESSON_ACTIVE` 자동 시작.
  - 새 어택 감지 후 **20ms 안정화 대기**를 거쳐 직전 음 잔향으로 잘못 통과하는 현상을 차단하고, `±30 cents` 이내 음정 일치 시 `Purity >= 0.60` + 타이밍(`±40ms` → `PERFECT`, 허용 윈도우 내 → `GOOD`) 또는 `NOISY` / `MISS` 판정.
  - 매 노트 부호 있는 타이밍 오차(`FAST`/`SLOW ms`) 및 누적 평균 오차 계산.
- **화면 구성:**
  - **1번 화면 (`MainMenuScreen`):** 가로형 픽셀아트 재즈마스터 배경(`assets/images/menu_bg.png`), 한글 폰트, 동적 레슨 선택, 3개 메뉴 버튼.
  - **2번 화면 (`LessonScreen`):** 상단 ~53% BPM 연동 가로 스크롤 무대 & 4프레임 재즈마스터 기타리스트 애니메이션 + HUD(`Sync -5/+5/AutoSync`, `Guitar: ON/OFF`, `Synth: ON/OFF`) / 하단 40% 악보(오선보 1/3 + 타브 2/3, 1:1 X축 동기화) / 최하단 진척도 바.
  - **3번 화면 (`SettingsScreen`):** 좌측 EADGBE 튜너 + 우측 오디오 장치(콤보 클릭/`Refresh` 실시간 재조회 및 신규 장치 자동 선택 유지)·싱크 오프셋(`-200~+200ms`)·판정 윈도우(`30~100ms`)·실시간 파형/dB 미터.
  - **결과 모달 (`ResultModal`):** 총점, 정확도(%), 최대 콤보, 판정별 개수, 평균 타이밍 오차(`FAST`/`SLOW`) 및 `Sync Offset 자동 보정` 제공.

---

## 4. POC 시점의 한계 및 다음 마일스톤 과제
- 현재는 **단음(Monophonic)** 판정만 가능하며, 여러 줄을 동시에 치는 **코드(Polyphonic)** 판정은 미지원.
- 세션 결과와 연주 오디오가 앱 종료 시 휘발되며, **사용자 구분·이력 축적·녹음 다시 듣기** 기능 부재.
- 레슨이 1차원 평면 목록으로만 나열되어 있어 카테고리/파라미터 확장성 부족 및 외부 백킹트랙 오디오 파일 연동 미지원.
- 이러한 한계를 체계적으로 해결하기 위해 `milestone_01.md` ~ `milestone_05.md`를 순차적으로 진행합니다.
