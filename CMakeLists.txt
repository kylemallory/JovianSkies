cmake_minimum_required(VERSION 3.21)
project(JovianSkies VERSION 0.1.0 LANGUAGES CXX)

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
  src/core/Ephemeris.cpp
  src/core/Ship.cpp
  src/core/LifeSupport.cpp
  src/core/Boom.cpp
  src/core/FlightAssist.cpp
  src/core/FuelLink.cpp
  src/core/Supply.cpp
  src/core/ShipDesign.cpp
  src/core/ShipSpec.cpp
  src/core/Terrain.cpp
  src/core/Navigation.cpp
  src/core/Scenarios.cpp
  src/core/Qualify.cpp
  src/core/Conformance.cpp
  src/core/World.cpp
)
target_include_directories(sj_core PUBLIC src)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(sj_core PRIVATE -Wall -Wextra)
endif()

enable_testing()
add_executable(sj_core_tests tests/test_core.cpp)
target_link_libraries(sj_core_tests PRIVATE sj_core)
# Test tiers. `ctest -L fast` after every build (seconds); plain `ctest` before a commit (fast + commit);
# `ctest -C flight -L flight` for the autopilot trips (minutes), which plain ctest never runs.
add_test(NAME core COMMAND sj_core_tests fast)
add_test(NAME core_commit COMMAND sj_core_tests commit_only)
# Flight: on screen in the game when there's a display (set SJ_HEADLESS=1 to force headless), otherwise headless
add_test(NAME core_flight CONFIGURATIONS flight COMMAND ${CMAKE_SOURCE_DIR}/tools/flight_tests.sh ${CMAKE_BINARY_DIR} WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
set_tests_properties(core PROPERTIES LABELS "fast;commit")
set_tests_properties(core_commit PROPERTIES LABELS commit)
set_tests_properties(core_flight PROPERTIES LABELS flight TIMEOUT 3600)

# --- Qt client: Qt 6 Core/Gui/OpenGL/Network (Multimedia optional) ---
if(SJ_BUILD_APP)
  find_package(Qt6 6.9 REQUIRED COMPONENTS Core Gui OpenGL Network)
  qt_standard_project_setup()

  # Ship assets: shape library, OBJ/MTL, part and ship assembly files (Qt Core/Gui, no OpenGL)
  add_library(sj_assets STATIC
    src/assets/Assembly.cpp
    src/assets/Interference.cpp
    src/assets/Obj.cpp
    src/assets/Shapes.cpp
    src/assets/ShipSpecBuild.cpp
    src/assets/ShipPackage.cpp
  )
  target_include_directories(sj_assets PUBLIC src)
  target_link_libraries(sj_assets PUBLIC sj_core Qt6::Core Qt6::Gui)

  # Command system: variables, commands, actions, binds (Qt Core only; shared by the console and, later, the local socket)
  add_library(sj_cmd STATIC src/cmd/Commands.cpp)
  target_include_directories(sj_cmd PUBLIC src)
  target_link_libraries(sj_cmd PUBLIC Qt6::Core)
  add_executable(sj_cmd_tests tests/test_cmd.cpp)
  target_link_libraries(sj_cmd_tests PRIVATE sj_cmd)
  add_test(NAME commands COMMAND sj_cmd_tests)
  set_tests_properties(commands PROPERTIES LABELS "fast;commit")

  # Ship bus: local socket for companion apps and automation (commands + subscriptions)
  add_library(sj_bus STATIC src/bus/Bus.cpp)
  target_include_directories(sj_bus PUBLIC src)
  target_link_libraries(sj_bus PUBLIC sj_cmd Qt6::Network)
  add_executable(sj_bus_tests tests/test_bus.cpp)
  target_link_libraries(sj_bus_tests PRIVATE sj_bus)
  add_test(NAME bus COMMAND sj_bus_tests)
  set_tests_properties(bus PROPERTIES LABELS "fast;commit")

  # Asset validation: every part and ship in assets/ loads and assembles cleanly.
  add_executable(sj_asset_tests tests/test_assets.cpp)
  target_link_libraries(sj_asset_tests PRIVATE sj_assets)
  target_compile_definitions(sj_asset_tests PRIVATE SJ_ASSET_DIR="${CMAKE_CURRENT_SOURCE_DIR}/assets")
  add_test(NAME assets COMMAND sj_asset_tests)
  set_tests_properties(assets PROPERTIES LABELS "fast;commit")

  # Bootstrap generator: wrote the built-in hulls out as part OBJs and assembly files (dev tool).
  add_executable(sj_partgen
    tools/partgen/main.cpp
    tools/partgen/PartGen.cpp
    tools/partgen/Metis.cpp
    tools/partgen/Amalthea.cpp
    tools/partgen/NewHulls.cpp
  )
  target_include_directories(sj_partgen PRIVATE tools/partgen)
  target_link_libraries(sj_partgen PRIVATE sj_assets sj_core)

  # Part forge: ship and cockpit parts from .forge definitions (docs/partforge/; dev tool).
  add_library(sj_forge STATIC
    tools/partforge/Lang.cpp
    tools/partforge/Field.cpp
    tools/partforge/Mesher.cpp
    tools/partforge/Skin.cpp
    tools/partforge/Hidden.cpp
    tools/partforge/Build.cpp
    tools/partforge/Export.cpp
    tools/partforge/Preview.cpp
  )
  target_include_directories(sj_forge PUBLIC tools/partforge)
  target_link_libraries(sj_forge PUBLIC sj_assets)
  add_executable(sj_partforge tools/partforge/main.cpp tools/partforge/Window.cpp)
  target_link_libraries(sj_partforge PRIVATE sj_forge)
  add_executable(sj_forge_tests tests/test_forge.cpp)
  target_link_libraries(sj_forge_tests PRIVATE sj_forge)
  target_compile_definitions(sj_forge_tests PRIVATE SJ_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME forge COMMAND sj_forge_tests units)
  add_test(NAME forge_parts COMMAND sj_forge_tests parts)
  set_tests_properties(forge PROPERTIES LABELS "fast;commit")
  set_tests_properties(forge_parts PROPERTIES LABELS commit)

  qt_add_executable(jovian-skies
    src/app/main.cpp
    src/app/Audio.cpp
    src/app/Console.cpp
    src/app/GameBus.cpp
    src/app/GameCommands.cpp
    src/app/GameWindow.cpp
    src/app/Hud.cpp
    src/app/Surfaces.cpp
    src/app/Menu.cpp
    src/app/BindCapture.cpp
    src/app/ResupplyDialog.cpp
    src/app/Mesh.cpp
    src/app/Net.cpp
    src/app/CommunityShips.cpp
    src/app/ProfileSheet.cpp
    src/app/Renderer.cpp
  src/app/TerrainRenderer.cpp
    src/app/Settings.cpp
    src/app/Textures.cpp
  )
  target_link_libraries(jovian-skies PRIVATE sj_core sj_assets sj_cmd sj_bus Qt6::Core Qt6::Gui Qt6::OpenGL Qt6::Network)
  # Ship assets are embedded (":/assets/..."); --assets <dir> loads them from disk instead.
  file(GLOB_RECURSE SJ_ASSET_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS
       ${CMAKE_CURRENT_SOURCE_DIR}/assets/palette.json
       ${CMAKE_CURRENT_SOURCE_DIR}/assets/parts/*
       ${CMAKE_CURRENT_SOURCE_DIR}/assets/ships/*)
  if(SJ_ASSET_FILES)
    qt_add_resources(jovian-skies "ship_assets" PREFIX "/" FILES ${SJ_ASSET_FILES})
  endif()
  # Sky and planet photographs (~16 MB of JPEG): linked as objects, stored uncompressed.
  file(GLOB SJ_TEXTURE_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/assets/textures/*.jpg)
  if(SJ_TEXTURE_FILES)
    if(APPLE)   # BIG_RESOURCES patches a single-architecture object file; a universal (arm64 + x86_64) build can't use it
      qt_add_resources(jovian-skies "textures" PREFIX "/" OPTIONS -no-compress FILES ${SJ_TEXTURE_FILES})
    else()
      qt_add_resources(jovian-skies "textures" PREFIX "/" BIG_RESOURCES OPTIONS -no-compress FILES ${SJ_TEXTURE_FILES})
    endif()
  endif()
  # Build id (git commit) so games refuse to join a different build.
  execute_process(COMMAND git describe --match "v*" --always --dirty WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                  OUTPUT_VARIABLE SJ_BUILD_ID OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
  if(NOT SJ_BUILD_ID)
    set(SJ_BUILD_ID "dev")
  endif()
  set_source_files_properties(src/app/Net.cpp src/app/GameBus.cpp PROPERTIES COMPILE_DEFINITIONS "SJ_BUILD_ID=\"${SJ_BUILD_ID}\"")
  # Sound is optional: built when Qt Multimedia is available, silent otherwise.
  find_package(Qt6 6.9 QUIET OPTIONAL_COMPONENTS Multimedia)
  if(TARGET Qt6::Multimedia)
    target_link_libraries(jovian-skies PRIVATE Qt6::Multimedia)
    target_compile_definitions(jovian-skies PRIVATE SJ_HAVE_AUDIO)
    message(STATUS "Jovian Skies: sound enabled (Qt Multimedia)")
  else()
    message(STATUS "Jovian Skies: Qt Multimedia not found, building without sound")
  endif()
  # Voice clips (generated once by tools/make_voice.sh; embedded so nothing is needed at runtime)
  file(GLOB SJ_VOICE_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/assets/voice/*.wav)
  if(SJ_VOICE_FILES)
    qt_add_resources(jovian-skies "voice" PREFIX "/" FILES ${SJ_VOICE_FILES})
  endif()
  # Weapon sound samples (assets/sfx/weapons/README.md)
  file(GLOB SJ_SFX_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/assets/sfx/weapons/*.wav)
  if(SJ_SFX_FILES)
    qt_add_resources(jovian-skies "sfx" PREFIX "/" FILES ${SJ_SFX_FILES})
  endif()
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    foreach(t jovian-skies sj_assets sj_asset_tests sj_partgen sj_forge sj_partforge sj_forge_tests sj_cmd sj_cmd_tests sj_bus sj_bus_tests)
      target_compile_options(${t} PRIVATE -Wall -Wextra)
    endforeach()
  endif()
  # Network: a dedicated server and headless pilots on this machine, flown through their buses (tests/net, tools/sjclient.py).
  # About a minute; part of plain ctest on Linux (UNIX sockets, Python 3), not of `-L fast`.
  if(UNIX AND NOT APPLE)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_FOUND)
      add_test(NAME net COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tests/net/test_net.py --binary $<TARGET_FILE:jovian-skies>)
      set_tests_properties(net PROPERTIES LABELS "net;commit" TIMEOUT 600)
    endif()
  endif()
  # Packaging per platform: Linux AppImage (tools/make_appimage.sh), Windows installer and macOS .dmg
  # (.github/workflows/release.yml).
  if(WIN32)
    # A windowed program (no console); the log also goes to a file (main.cpp). Icon from the resource script.
    set_target_properties(jovian-skies PROPERTIES WIN32_EXECUTABLE ON)
    target_sources(jovian-skies PRIVATE packaging/windows/jovian-skies.rc)
    install(TARGETS jovian-skies RUNTIME DESTINATION .)
  elseif(APPLE)
    # An app bundle, "Jovian Skies.app". The icon set is made from the PNG with the system's own tools.
    set(SJ_ICONSET ${CMAKE_CURRENT_BINARY_DIR}/jovian-skies.iconset)
    set(SJ_ICNS ${CMAKE_CURRENT_BINARY_DIR}/jovian-skies.icns)
    file(MAKE_DIRECTORY ${SJ_ICONSET})
    foreach(sz 16 32 128 256)
      math(EXPR sz2 "${sz} * 2")
      execute_process(COMMAND sips -z ${sz} ${sz} ${CMAKE_CURRENT_SOURCE_DIR}/packaging/jovian-skies.png --out ${SJ_ICONSET}/icon_${sz}x${sz}.png OUTPUT_QUIET)
      execute_process(COMMAND sips -z ${sz2} ${sz2} ${CMAKE_CURRENT_SOURCE_DIR}/packaging/jovian-skies.png --out ${SJ_ICONSET}/icon_${sz}x${sz}@2x.png OUTPUT_QUIET)
    endforeach()
    execute_process(COMMAND iconutil -c icns ${SJ_ICONSET} -o ${SJ_ICNS})
    set_source_files_properties(${SJ_ICNS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(jovian-skies PRIVATE ${SJ_ICNS})
    set_target_properties(jovian-skies PROPERTIES
      MACOSX_BUNDLE ON
      OUTPUT_NAME "Jovian Skies"
      MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in
      MACOSX_BUNDLE_BUNDLE_NAME "Jovian Skies"
      MACOSX_BUNDLE_GUI_IDENTIFIER "io.github.kylemallory.jovianskies"
      MACOSX_BUNDLE_ICON_FILE jovian-skies.icns
      MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
      MACOSX_BUNDLE_BUNDLE_VERSION ${SJ_BUILD_ID})
    install(TARGETS jovian-skies BUNDLE DESTINATION .)
  else()
    include(GNUInstallDirs)
    install(TARGETS jovian-skies RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES packaging/jovian-skies.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES packaging/jovian-skies.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps)
  endif()
endif()
