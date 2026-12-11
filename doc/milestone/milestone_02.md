# Milestone 02: 실시간 연주 녹음/재생 및 상세 결과 리포트

> **목표:** 학습 중 연주한 기타 사운드를 실시간으로 무손실 WAV 녹음하여 **결과 화면에서 바로 다시 들어볼 수 있게** 하고, **시간대별/세션별 정확도 추이를 시각화하는 학습 리포트 화면**을 구현합니다.

---

## 1. 핵심 설계 원칙 (실시간 오디오 스레드 안전성)
- 오디오 콜백(`AudioEngine::processInput`) 내부에서 절대로 파일 쓰기(`fwrite`)나 동적 할당을 수행하지 않습니다.
- **Lock-free SPSC 녹음 링 버퍼 + 전용 백그라운드 Writer 스레드** 구조를 채택해 오디오 드롭 없이 안전하게 WAV 파일을 기록합니다.

```text
[Audio Input Thread] --(Lock-free SPSC 64KB Ring)--> [Disk Writer Thread] --> data/recordings/<user_id>/<session_id>.wav
```

---

## 2. 세부 작업 범위

### 2.1 비동기 실시간 WAV 레코더 (`src/audio/AudioRecorder.h/.cpp`)
- `AudioEngine::processInput`에서 녹음 활성 상태일 때 모노(또는 드라이 기타 + 신스 믹스 선택 옵션) float 샘플을 Lock-free 링 버퍼에 push.
- 백그라운드 `std::thread`가 일정 청크(예: 4096샘플) 단위로 꺼내어 16-bit PCM WAV 포맷으로 디스크에 순차 기록(`data/recordings/<user_id>/<session_id>.wav`).
- `LESSON_ACTIVE` 진입 시 자동 녹음 시작, `LESSON_RESULT` 도달 시 헤더 길이 갱신 후 파일 닫기 및 DB `sessions.recording_path` 업데이트.
- `LESSON_ACTIVE` 중도 포기(메인으로 복귀/다시하기) 시 임시 녹음 파일 정리.

### 2.2 결과 화면 내 녹음 플레이어 (`src/audio/AudioPlayer.h/.cpp`, `ResultModal`)
- `SynthAudio` 출력 스트림(기존 `RtAudio` 출력)을 공유해 녹음된 WAV 파일을 재생(Raylib `raudio` 미사용 규칙 유지).
- **결과 화면 재생 UI:**
  - `[재생 / 일시정지]`, 현재 재생 시간 / 전체 길이(`00:12 / 00:24`), 클릭 가능한 타임라인 시크바.
  - **판정 마커 연동:** 시크바 위에 각 노트의 판정 결과 색상(녹색: `PERFECT`/`GOOD`, 주황: `NOISY`, 적색: `MISS`)을 점/막대로 표시하여, **틀린 구간을 클릭하면 해당 시점 1초 전부터 바로 들어볼 수 있도록** 구현.

### 2.3 상세 결과 리포트 & 시간대별 현황 화면 (`src/ui/ReportScreen.h/.cpp`)
- 메인 화면(`MainMenuScreen`)에 `[학습 리포트]` 메뉴 버튼 추가 (또는 결과 화면에서 `[전체 이력 보기]` 이동).
- 현재 선택된 사용자의 SQLite `sessions` / `note_logs` 데이터를 조회해 다음 차트/지표를 시각화(Raylib 2D 차트 또는 ImGui Plot):
  1. **시간대별(최근 N회 / 일별·시간대별) 정확도 추이 그래프:**
     - X축: 세션 시간(또는 날짜/시간대), Y축: `음정 정확도(%)` & `박자 정확도(%)` 듀얼 라인 차트.
  2. **세션 내 구간별 타이밍 오차 산점도:**
     - 특정 세션 선택 시 노트 순서별 `FAST(-ms)` / `SLOW(+ms)` 분포와 `Purity(%)` 추이 확인.
  3. **과거 세션 목록 및 다시 듣기:**
     - 과거에 완료한 레슨 기록을 클릭해 상세 수치를 확인하고 해당 세션의 녹음 WAV를 즉시 재생.

---

## 3. 예상 변경 / 신규 파일
- `src/audio/AudioRecorder.h/.cpp` (신규 - Lock-free SPSC + 백그라운드 WAV Writer)
- `src/audio/AudioPlayer.h/.cpp` (신규 - WAV 로더 및 `SynthAudio` 믹서 연동 재생)
- `src/ui/ReportScreen.h/.cpp` (신규 - 시간대별/세션별 정확도 리포트 화면)
- `src/audio/AudioEngine.h/.cpp` (레코더 싱크 연결)
- `src/audio/SynthAudio.h/.cpp` (플레이어 PCM 스트림 믹싱 경로 추가)
- `src/ui/ResultModal.h/.cpp`, `src/ui/LessonScreen.cpp`, `src/ui/MainMenuScreen.cpp`, `src/main.cpp`

---

## 4. 완료 검증 기준 (Verification Checklist)
- [ ] 학습 중 녹음을 켠 상태에서도 오디오 드롭/끊김 없이 60fps와 저지연 모니터링이 유지되는가?
- [ ] 악보 완주 후 결과 화면에서 `[재생]` 버튼을 누르면 방금 연주한 내 기타 소리가 정상 재생되는가?
- [ ] 시크바의 `MISS`/`NOISY` 마커를 클릭하면 해당 틀린 구간으로 즉시 이동해 들어볼 수 있는가?
- [ ] `[학습 리포트]` 화면에서 현재 사용자의 시간대별 음정·박자 정확도 추이 그래프와 과거 세션 목록이 정상 표시되는가?
