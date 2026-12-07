cmake_minimum_required(VERSION 3.20)
project(GuitarTrainerPOC LANGUAGES C CXX)

# CMake 4.x 환경에서 구버전(3.5 미만) 선언 외부 라이브러리 빌드 허용
set(CMAKE_POLICY_VERSION_MINIMUM 3.5 CACHE STRING "" FORCE)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

# 1. RtAudio (Raylib보다 먼저 로드 및 uninstall 타겟명 분리)
set(RTAUDIO_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(RTAUDIO_TARGETNAME_UNINSTALL "rtaudio_uninstall" CACHE STRING "" FORCE)
if(WIN32)
    set(RTAUDIO_API_ASIO ON CACHE BOOL "" FORCE)
    set(RTAUDIO_API_WASAPI ON CACHE BOOL "" FORCE)
endif()
FetchContent_Declare(
    rtaudio
    GIT_REPOSITORY https://github.com/thestk/rtaudio.git
    GIT_TAG 6.0.1
)
FetchContent_MakeAvailable(rtaudio)

# 2. Raylib (내장 raudio 비활성화)
set(SUPPORT_MODULE_RAUDIO OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    raylib
    GIT_REPOSITORY https://github.com/raysan5/raylib.git
    GIT_TAG 5.5
)
FetchContent_MakeAvailable(raylib)

# 3. Dear ImGui + rlImGui 정적 라이브러리 구성
file(GLOB IMGUI_SOURCES
    third_party/imgui/*.cpp
    third_party/rlImGui/rlImGui.cpp
)
add_library(rlimgui STATIC ${IMGUI_SOURCES})
target_include_directories(rlimgui PUBLIC
    third_party/imgui
    third_party/rlImGui
)
target_link_libraries(rlimgui PUBLIC raylib)

# 4. KissFFT 정적 라이브러리 구성
add_library(kissfft STATIC
    third_party/kissfft/kiss_fft.c
    third_party/kissfft/kiss_fftr.c
)
target_include_directories(kissfft PUBLIC third_party/kissfft)
if(NOT MSVC)
    target_compile_options(kissfft PRIVATE -U_OPENMP)
endif()

# 5. 메인 실행 파일 및 소스 등록
file(GLOB_RECURSE APP_SOURCES "src/*.cpp")
add_executable(${PROJECT_NAME} ${APP_SOURCES})

# Windows ASIO SDK 소스 및 경로 연결
if(WIN32)
    file(GLOB ASIO_SOURCES "third_party/asiosdk/*.cpp")
    target_sources(${PROJECT_NAME} PRIVATE ${ASIO_SOURCES})
    target_include_directories(${PROJECT_NAME} PRIVATE third_party/asiosdk)
    target_link_libraries(${PROJECT_NAME} PRIVATE winmm ole32)
endif()

target_include_directories(${PROJECT_NAME} PRIVATE src)
target_link_libraries(${PROJECT_NAME} PRIVATE
    raylib
    rtaudio
    rlimgui
    kissfft
)
