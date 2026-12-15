cmake_minimum_required(VERSION 3.20)
project(BossKey VERSION 1.0.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/bin/$<CONFIG>")
if(MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
  add_compile_options(/W4 /WX /permissive- /utf-8)
endif()
add_compile_definitions(UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)

add_library(bosskey_win32 INTERFACE)
target_include_directories(bosskey_win32 INTERFACE include)
target_link_libraries(bosskey_win32 INTERFACE ole32 user32 shell32 d2d1 dwrite gdi32 gdiplus)

add_library(bosskey_live_scenes STATIC
  src/windows/live_sysadmin_scene.cpp
  src/windows/workspaces.cpp
  src/windows/scene_desk.cpp
  src/windows/console_reports.cpp
  src/windows/live_sysadmin_commands.cpp
  src/windows/live_sysadmin_scenes_a.cpp
  src/windows/live_sysadmin_scenes_b.cpp
  src/windows/live_sysadmin_scenes_c.cpp
  src/windows/live_sysadmin_scenes_d.cpp)
target_link_libraries(bosskey_live_scenes PUBLIC bosskey_win32)

set(BOSSKEY_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/resources/boss-key.manifest.in"
  "${BOSSKEY_GENERATED_DIR}/boss-key.manifest"
  @ONLY)
configure_file(
  "${CMAKE_CURRENT_SOURCE_DIR}/resources/boss-key.rc.in"
  "${BOSSKEY_GENERATED_DIR}/boss-key.rc"
  @ONLY)

add_executable(BossKey WIN32
  src/windows/boss_key_main.cpp
  src/windows/boss_key_form.cpp
  src/windows/boss_key_form_render.cpp
  "${BOSSKEY_GENERATED_DIR}/boss-key.rc")
target_include_directories(BossKey PRIVATE resources "${BOSSKEY_GENERATED_DIR}")
target_link_libraries(BossKey PRIVATE bosskey_live_scenes)
if(MSVC)
  target_link_options(BossKey PRIVATE /MANIFEST:NO)
elseif(MINGW)
  target_link_options(BossKey PRIVATE -municode -static -static-libgcc -static-libstdc++)
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(bosskey_tests tests/boss_key_tests.cpp)
  target_include_directories(bosskey_tests PRIVATE include)
  add_test(NAME bosskey_core COMMAND bosskey_tests)

  add_executable(bosskey_windows_tests
    tests/windows_boss_key_tests.cpp
    src/windows/boss_key_form.cpp
    src/windows/boss_key_form_render.cpp)
  target_link_libraries(bosskey_windows_tests PRIVATE bosskey_live_scenes)
  add_test(NAME bosskey_windows COMMAND bosskey_windows_tests)
  add_test(NAME bosskey_windows_isolated COMMAND bosskey_windows_tests --isolated-cover)
endif()

install(TARGETS BossKey RUNTIME DESTINATION .)
install(FILES LICENSE README.md README.uk.md CHANGELOG.md DESTINATION .)

set(CPACK_GENERATOR "ZIP")
set(CPACK_PACKAGE_NAME "BossKey")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_FILE_NAME "BossKey-v${PROJECT_VERSION}-win64")
set(CPACK_INCLUDE_TOPLEVEL_DIRECTORY ON)
include(CPack)
