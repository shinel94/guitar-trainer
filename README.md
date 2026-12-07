# Guitar Trainer POC (실시간 기타 학습 솔루션)

오디오 인터페이스와 일렉 기타를 PC에 직접 연결하여, 실시간 연주 입력(음높이·타이밍·배음 순수도)을 분석하고 오선보/타브악보 스크롤 및 즉각적인 판정 피드백을 제공하는 게이미피케이션 기반 기타 학습 데스크톱 애플리케이션입니다.

---

## 1. 핵심 목표 (POC Scope)
1. **초저지연 오디오 입출력:** 전용 오디오 드라이버(macOS CoreAudio / Windows ASIO)를 통한 15ms 미만 레이턴시 기타 원음 캡처.
2. **정밀 연주 판별 (`AudioAnalyzer`):** 단순 피치($f_0$) 검출을 넘어 **어택(피킹) 감지** 및 **배음 순수도(Harmonic Purity)** 분석을 통해 불필요한 줄 울림(뮤트 실패)까지 구분.
3. **오디오 클럭 기반 동기화:** 마스터 오디오 클럭(`masterClockMs`)을 기준으로 상단 오선보와 하단 6줄 타브악보를 1:1 수직 동기 스크롤.

---

## 2. 확정 기술 스택 및 빌드 제약사항

| 계층 | 채택 기술 | 버전 / 규격 | 역할 |
| :--- | :--- | :--- | :--- |
| **언어 / 빌드** | **C++ / CMake** | C++17, CMake 3.20+ (4.x 호환) | 단일 프로세스 내 오디오-렌더링 제로 오버헤드 통신 |
| **오디오 I/O** | **RtAudio** | v6.0.1 | 장치 스캔, 채널 라우팅, 고정 버퍼(64~512) 스트림 제어 |
| **DSP 분석** | **MPM (NSDF) + KissFFT** | C++ 구현체 + KissFFT v131 | 실시간 $f_0$ 검출(서브샘플 보간), FFT 스펙트럼, 배음 순수도 및 어택 감지 |
| **신스 & 모니터 출력** | **RtAudio (`SynthAudio`)** | Lock-free SPSC 8-Voice | 가이드 신스 재생 및 적응형 리샘플링 기반 실시간 기타 모니터링(캐비닛 필터) |
| **그래픽 루프** | **Raylib** | v5.5 (`raudio` 비활성화) | 메인 UI, 오선보/타브 스크롤, 튜너 게이지, 판정 이펙트 |
| **UI 컴포넌트** | **rlImGui (Dear ImGui)** | v1.90+ | 오디오 장치 선택, 싱크/판정 슬라이더, 디버그 파형 뷰 |

### 필수 빌드 및 아키텍처 규칙 (엄수)
* **CMake 4.x 호환성:** 루트 `CMakeLists.txt`에 `set(CMAKE_POLICY_VERSION_MINIMUM 3.5 CACHE STRING "" FORCE)`가 반드시 선언되어야 합니다.
* **의존성 로드 순서:** `RtAudio`를 `Raylib`보다 먼저 `FetchContent_MakeAvailable`로 로드하고, `RTAUDIO_TARGETNAME_UNINSTALL`을 `"rtaudio_uninstall"`로 분리하여 `uninstall` 타겟 충돌(CMP0002)을 방지합니다.
* **오디오 충돌 방지:** Raylib 빌드 시 `SUPPORT_MODULE_RAUDIO OFF`를 유지하고 `InitAudioDevice()`를 호출하지 않습니다.
* **헤더 격리 (Win32 매크로 충돌 방지):** `RtAudio.h`는 절대 헤더 파일(`.h`)에서 include하지 않고, 전방 선언(`class RtAudio;`) 후 `.cpp` 파일 내부에서만 include합니다.

---

## 3. 멀티스레드 아키텍처

* **Audio Callback Thread (44.1kHz / 48kHz, Buffer 64~512 samples):**
  * 지정된 모노 입력 채널 샘플 추출 및 소프트웨어 게인 적용.
  * `AudioAnalyzer` 실행 → 주파수($f_0$), 신뢰도, 배음 순수도(`0.0~1.0`), 어택 여부(`isOnset`), RMS/Peak 산출.
  * 누적 샘플 수 기반 마스터 클럭(`masterClockMs_`) 갱신 및 `std::atomic` / Lock-free SPSC 링 버퍼 기록.
* **Main / Render Thread (60fps+):**
  * Lock-free 방식으로 최신 분석 결과 및 파형 데이터를 읽어 현재 `AppState`에 맞는 화면 렌더링 및 판정 수행.

---

## 4. 화면 구성 및 상태 머신 (UI / UX)

### 4.1 상태 전이 (`AppState`)
* `MAIN_MENU` (1번 화면)
  * `[학습하기]` → `LESSON_WAIT` (2번 화면 대기)
  * `[설정하기]` → `SETTINGS_TUNING` (3번 화면)
  * `[종료하기]` → 애플리케이션 종료
* `SETTINGS_TUNING` (3번 화면)
  * `[저장 및 돌아가기]` → JSON 설정 저장 후 `MAIN_MENU` 복귀
* `LESSON_WAIT` (2번 화면 - 시작 대기)
  * 중앙 오버레이 안내: *"기타 소리를 내거나 '학습 시작'을 누르면 시작됩니다"*
  * `[학습 시작]` 클릭 또는 **첫 번째 목표 음 입력 감지 시** 즉시 `LESSON_ACTIVE` 전환.
* `LESSON_ACTIVE` (2번 화면 - 연주 진행)
  * 모든 노트 통과 시 → `LESSON_RESULT` (결과 요약 모달)
  * `ESC` 입력 시 → 일시정지 메뉴(계속하기 / 다시하기 / 메인으로)

### 4.2 화면별 상세 레이아웃
1. **1번 화면 (`MainMenuScreen`):** 가로형 픽셀아트 재즈마스터 기타·앰프 스튜디오 배경(`assets/images/menu_bg.png`), 타이틀, `assets/lessons/*.json` 동적 레슨 선택, 중앙 세로 버튼 3개(`학습하기`, `설정하기`, `종료하기`).
2. **2번 화면 (`LessonScreen`):**
   * **상단 무대 뷰 (~53%):** BPM 동기화 가로 스크롤 픽셀아트 무대 배경, 4프레임 재즈마스터 기타리스트 스트럼 애니메이션, 4비트 박자 인디케이터, 실시간 점수/콤보, 리듬게임 스타일 싱크 조절(`-5` / `Sync ±Xms` / `+5` / `AutoSync`), `Guitar: ON/OFF` & `Synth: ON/OFF` 토글.
   * **하단 악보 영역 (40%):** 상단 **1/3** 높은음자리표 오선보 트랙 + 하단 **2/3** 6줄 타브악보 트랙 (X축 1:1 수직 동기 스크롤, 1마디 4박자 카운트인 정렬).
   * **좌측 20% 지점:** 수직 판정선(Judgment Line), 신스 사운드 트리거, 타격 링 이펙트 및 판정/타이밍(`PERFECT!`, `GOOD!`, `NOISY!`, `MISS`, `FAST`/`SLOW ms`) 피드백.
   * **최하단:** 현재 학습 진척도 바(`0% ~ 100%`).
   * **악보 데이터 (`assets/lessons/*.json`):** 코드 수정 없이 JSON 파일 추가로 레슨 확장 가능(`title`, `subtitle`, `bpm`, `notes`).
   * **결과 요약 (`ResultModal`):** 총점, 정확도(%), 최대 콤보, 판정별 개수, 평균 타이밍 오차(`FAST`/`SLOW`), `Sync Offset 자동 보정`, `[다시 학습]` / `[메인으로]` 제공.
3. **3번 화면 (`SettingsScreen`):**
   * **좌측 패널 (EADGBE 튜너):** 6개 현(`E2`, `A2`, `D3`, `G3`, `B3`, `E4`) 시각화 라인, 현재 감지 줄 하이라이트, `-50 ~ +50 cents` 게이지 바늘(`±5 cents` 이내 녹색 점등).
   * **우측 패널 (오디오 및 싱크):** 드라이버 API, 입력 장치(드롭다운 클릭 시 실시간 재조회 및 신규 장치 자동 선택), 입력 채널, 샘플레이트/버퍼 설정, 입력 게인/레벨 미터, 오디오 싱크 오프셋(`-200ms ~ +200ms`), 판정 허용 범위(`Judgment Window`) 슬라이더.

---

## 5. 연주 판정 알고리즘 (`AudioAnalyzer` & `JudgeEngine`)

1. **기본 주파수($f_0$) 및 배음 보정 (YIN / MPM):**
   * 입력 프레임에서 $f_0$와 주기성 신뢰도를 추출하고, 2배음($2f_0$) 오인식 시 FFT 스펙트럼의 $f_{\text{target}}$ 에너지를 확인하여 기본음으로 보정.
2. **배음 순수도 (`Purity`):**
   $$\text{Purity} = \frac{\sum_{k=1}^{6} E(k \cdot f_{\text{target}})}{E_{\text{total}}}$$
   * 음높이는 맞으나 `Purity < 0.60`이면 다른 줄 울림이 섞인 것으로 간주하여 **`NOISY`** 판정.
3. **어택 감지 (`Onset Detection`):**
   * 직전 프레임 대비 RMS 에너지 급증($\Delta \text{RMS}$) 및 고주파 스펙트럼 플럭스를 감지하여 새 피킹(`isOnset`) 여부를 판별(이전 음 잔향 통과 방지).
4. **최종 판정 분기:**
   * 보정 시각 $t_{\text{adj}} = t_{\text{audio}} - \text{SyncOffset}_{\text{ms}}$, 오차 $\Delta t = |t_{\text{adj}} - t_{\text{note}}|$
   * 음정 일치($|\text{cents}| \le 30$) & `isOnset` & `Purity >= 0.60`: $\Delta t \le 40\text{ms}$ → **`PERFECT`**, $\Delta t \le 90\text{ms}$ → **`GOOD`**
   * 음정 일치 & `Purity < 0.60` → **`NOISY`**
   * 시간 초과 또는 오음 → **`MISS`**

---

## 6. 빌드 및 실행 방법

```bash
# 초기 구성 및 빌드
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build

# 실행 (macOS / Linux)
./build/GuitarTrainerPOC
```

