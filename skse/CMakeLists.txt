cmake_minimum_required(VERSION 3.21)

project(
    AhShitRim
    VERSION 0.3.0
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# CommonLibSSE-NG is a git submodule pinned to a release tag. On GitHub Actions it links the
# matching prebuilt bundle instead of compiling from source (see extern/CommonLibSSE-NG/PREBUILT.md).
set(BUILD_TESTS OFF CACHE BOOL "Skip CommonLibSSE-NG unit tests" FORCE)
# One DLL for Skyrim SE 1.5.97 and AE (VR stays on too, CommonLib's default and its prebuilt bundle's): every address
# is picked at runtime from Address Library. docs/DEV_SETUP.md, "Skyrim SE and AE".
set(ENABLE_SKYRIM_SE ON CACHE BOOL "Skyrim SE 1.5.97" FORCE)
set(ENABLE_SKYRIM_AE ON CACHE BOOL "Skyrim AE 1.6+" FORCE)
add_subdirectory(extern/CommonLibSSE-NG commonlib EXCLUDE_FROM_ALL)
# Only defined by the prebuilt path upstream, so include the helper explicitly for source builds too.
include(extern/CommonLibSSE-NG/cmake/CommonLibSSE.cmake)

add_commonlibsse_plugin(
    ${PROJECT_NAME}
    NAME "AhShitRim"
    AUTHOR "Marek Uncik"
    SOURCES src/main.cpp src/link/LinkService.cpp src/player/PlayerSync.cpp src/player/Activation.cpp src/player/Conversation.cpp src/player/Chatter.cpp src/player/AmmuNation.cpp src/player/DebugMenu.cpp src/player/WardrobeSync.cpp src/player/GarageSync.cpp src/player/Looting.cpp src/player/GunRewards.cpp src/player/Missions.cpp src/player/Respawns.cpp src/player/Spawner.cpp src/player/Ground.cpp src/player/Turf.cpp src/player/Vitals.cpp src/player/CombatBalance.cpp src/player/SaveState.cpp src/player/Arms.cpp src/player/CheatCodes.cpp src/player/Police.cpp src/player/Shots.cpp src/player/Shouting.cpp src/player/People.cpp src/player/Projectiles.cpp src/player/WorldPickups.cpp src/player/VehicleFx.cpp src/player/Headlights.cpp src/player/CarHits.cpp src/player/LockOn.cpp src/player/StealthKills.cpp src/player/Riders.cpp src/player/Homies.cpp src/player/Hitboxes.cpp src/player/Puffs.cpp src/player/Particles.cpp src/player/ObjectHits.cpp src/body/MuzzleFlash.cpp src/collision/CollisionSampler.cpp src/collision/StaticMeshes.cpp src/body/ModelView.cpp src/hud/SaHud.cpp src/hud/SkyrimMessages.cpp src/hud/RadarScene.cpp src/hud/WorldMap.cpp src/hud/Overlay.cpp src/audio/SaAudio.cpp src/debug/StreamTest.cpp src/power/KeepAwake.cpp src/debug/HitTest.cpp src/debug/LoadTest.cpp ../protocol/cpp/link.cpp src/body/SceneLights.cpp
)

target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)
target_include_directories(${PROJECT_NAME} PRIVATE src ../protocol/cpp)
# The link's version stamp carries the release (the launcher compares it with the ASI's).
target_compile_definitions(${PROJECT_NAME} PRIVATE AHSHITRIM_VERSION="${PROJECT_VERSION}")
# The shared link code includes <Windows.h> itself and must not pick up CommonLib's PCH.
set_source_files_properties(../protocol/cpp/link.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# So does the overlay, which needs the real d3d11.h.
set_source_files_properties(src/hud/Overlay.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
# And the display request, which needs <Windows.h> for its power API.
set_source_files_properties(src/power/KeepAwake.cpp PROPERTIES SKIP_PRECOMPILE_HEADERS ON)

# skse-test-kit (docs/DEV_SETUP.md, "Test sessions"): agent-driven test sessions, in dev builds only. scripts/build.ps1
# turns it on when the submodule is there; CI and scripts/package.ps1 leave it off, so a release DLL never has it. The
# submodule is never fetched by a plain or recursive clone (update = none in .gitmodules); without it a dev build
# goes on without the kit and says so.
option(AHSHITRIM_TEST_KIT "Link skse-test-kit for test sessions (dev builds only)" OFF)
set(AHSHITRIM_TEST_KIT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/extern/skse-test-kit" CACHE PATH "The skse-test-kit checkout")
set(AHSHITRIM_WITH_TEST_KIT OFF)
if(AHSHITRIM_TEST_KIT)
    if(EXISTS "${AHSHITRIM_TEST_KIT_DIR}/CMakeLists.txt")
        add_subdirectory("${AHSHITRIM_TEST_KIT_DIR}" skse-test-kit)
        set(AHSHITRIM_WITH_TEST_KIT ON)
    else()
        message(WARNING "AHSHITRIM_TEST_KIT is on, but ${AHSHITRIM_TEST_KIT_DIR} is empty: building without the test kit. "
            "Fetch it with: git submodule update --init --checkout skse/extern/skse-test-kit")
    endif()
endif()
if(AHSHITRIM_WITH_TEST_KIT)
    # Only TestKit.cpp sees the kit's headers and the library file is linked as it is (CommonLib is already linked),
    # so turning the option on or off rebuilds that file and the link, not every source.
    target_sources(${PROJECT_NAME} PRIVATE src/debug/TestKit.cpp)
    set_source_files_properties(src/debug/TestKit.cpp PROPERTIES INCLUDE_DIRECTORIES "${AHSHITRIM_TEST_KIT_DIR}/include")
    add_dependencies(${PROJECT_NAME} skse_test_kit)
    target_link_libraries(${PROJECT_NAME} PRIVATE "$<TARGET_FILE:skse_test_kit>")
    message(STATUS "AhShitRim: with skse-test-kit (${AHSHITRIM_TEST_KIT_DIR})")
else()
    target_sources(${PROJECT_NAME} PRIVATE src/debug/TestKitOff.cpp)
endif()
