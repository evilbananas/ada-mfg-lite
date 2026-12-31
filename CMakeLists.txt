cmake_minimum_required(VERSION 3.25)
project(ada-mfg-lite VERSION 0.1.0 LANGUAGES C CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# ReShade, Streamline and MinHook sources. A RenoDX checkout has all three.
set(DEPENDENCIES_DIR "${CMAKE_SOURCE_DIR}/../renodx/external" CACHE PATH "Folder with reshade, Streamline and minhook")

add_library(patches STATIC src/timing_kernel.cpp src/unlock.cpp)
target_compile_options(patches PRIVATE /W4 /utf-8)
target_compile_definitions(patches PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)

file(GLOB MINHOOK_SOURCES ${DEPENDENCIES_DIR}/minhook/src/*.c ${DEPENDENCIES_DIR}/minhook/src/hde/hde64.c)
add_library(minhook STATIC ${MINHOOK_SOURCES})
target_include_directories(minhook SYSTEM PUBLIC ${DEPENDENCIES_DIR}/minhook/include)

add_library(addon SHARED src/addon.cpp src/version.rc)
target_compile_definitions(addon PRIVATE
  VERSION_TEXT="${PROJECT_VERSION}"
  VERSION_COMMAS=${PROJECT_VERSION_MAJOR},${PROJECT_VERSION_MINOR},${PROJECT_VERSION_PATCH},0)
set_target_properties(addon PROPERTIES PREFIX "" OUTPUT_NAME ada-mfg-lite SUFFIX .addon64)
target_compile_options(addon PRIVATE /W4 /utf-8 /external:W0)
target_include_directories(addon SYSTEM PRIVATE ${DEPENDENCIES_DIR}/reshade ${DEPENDENCIES_DIR}/Streamline/include)
target_link_libraries(addon PRIVATE patches minhook)

add_executable(check tests/check.cpp)
target_compile_options(check PRIVATE /W4 /utf-8)
target_link_libraries(check PRIVATE patches bcrypt)

add_executable(host tests/host.cpp)
target_compile_options(host PRIVATE /W4 /utf-8)
target_compile_definitions(host PRIVATE UNICODE _UNICODE)

add_executable(tags tests/tags.cpp)
target_compile_options(tags PRIVATE /W4 /utf-8 /external:W0)
target_compile_definitions(tags PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_include_directories(tags SYSTEM PRIVATE ${DEPENDENCIES_DIR}/Streamline/include)

add_executable(options tests/options.cpp)
target_compile_options(options PRIVATE /W4 /utf-8 /external:W0)
target_compile_definitions(options PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
target_include_directories(options SYSTEM PRIVATE ${DEPENDENCIES_DIR}/Streamline/include)

add_executable(status tests/status.cpp)
target_compile_options(status PRIVATE /W4 /utf-8 /external:W0)
target_compile_definitions(status PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
# ImGui only for its types. The test never draws, so nothing from it has to be linked.
target_include_directories(status SYSTEM PRIVATE ${DEPENDENCIES_DIR}/Streamline/include ${DEPENDENCIES_DIR}/reshade/deps/imgui)

add_executable(mfg-update-check WIN32 tools/mfg-update-check.cpp)
target_compile_options(mfg-update-check PRIVATE /W4 /utf-8)
target_compile_definitions(mfg-update-check PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE)
