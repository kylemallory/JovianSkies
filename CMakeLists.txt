cmake_minimum_required(VERSION 3.21)
project(SkiesOfJupiter VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

option(SJ_BUILD_APP "Build the Qt client" ON)

# --- Simulation core: plain C++20, no Qt (reusable by a headless server) ---
add_library(sj_core STATIC
  src/core/Allocator.cpp
  src/core/Ship.cpp
  src/core/ShipDesign.cpp
  src/core/World.cpp
)
target_include_directories(sj_core PUBLIC src)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(sj_core PRIVATE -Wall -Wextra)
endif()

enable_testing()
add_executable(sj_core_tests tests/test_core.cpp)
target_link_libraries(sj_core_tests PRIVATE sj_core)
add_test(NAME core COMMAND sj_core_tests)

# --- Qt client: Qt 6 Core/Gui/OpenGL/Network (Multimedia optional) ---
if(SJ_BUILD_APP)
  find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui OpenGL Network)
  qt_standard_project_setup()
  qt_add_executable(skies
    src/app/main.cpp
    src/app/Audio.cpp
    src/app/GameWindow.cpp
    src/app/Hud.cpp
    src/app/Mesh.cpp
    src/app/Net.cpp
    src/app/Renderer.cpp
    src/app/Textures.cpp
  )
  target_link_libraries(skies PRIVATE sj_core Qt6::Core Qt6::Gui Qt6::OpenGL Qt6::Network)
  # Build id (git commit) so games refuse to join a different build.
  execute_process(COMMAND git describe --always --dirty WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                  OUTPUT_VARIABLE SJ_BUILD_ID OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(NOT SJ_BUILD_ID)
    set(SJ_BUILD_ID "dev")
  endif()
  set_source_files_properties(src/app/Net.cpp PROPERTIES COMPILE_DEFINITIONS "SJ_BUILD_ID=\"${SJ_BUILD_ID}\"")
  # Sound is optional: built when Qt Multimedia is available, silent otherwise.
  find_package(Qt6 6.5 QUIET OPTIONAL_COMPONENTS Multimedia)
  if(TARGET Qt6::Multimedia)
    target_link_libraries(skies PRIVATE Qt6::Multimedia)
    target_compile_definitions(skies PRIVATE SJ_HAVE_AUDIO)
    message(STATUS "Skies of Jupiter: sound enabled (Qt Multimedia)")
  else()
    message(STATUS "Skies of Jupiter: Qt Multimedia not found, building without sound")
  endif()
  # Voice clips (generated once by tools/make_voice.sh; embedded so nothing is needed at runtime)
  file(GLOB SJ_VOICE_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/assets/voice/*.wav)
  if(SJ_VOICE_FILES)
    qt_add_resources(skies "voice" PREFIX "/" FILES ${SJ_VOICE_FILES})
  endif()
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(skies PRIVATE -Wall -Wextra)
  endif()
  include(GNUInstallDirs)
  install(TARGETS skies RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  install(FILES packaging/skies-of-jupiter.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  install(FILES packaging/skies-of-jupiter.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps)
endif()
