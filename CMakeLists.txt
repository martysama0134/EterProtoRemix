cmake_minimum_required(VERSION 3.25)
file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/VERSION ETERPROTO_VERSION LIMIT_COUNT 1)
project(eterproto VERSION ${ETERPROTO_VERSION} LANGUAGES CXX RC)
# Shown in the exe properties (Details: Copyright), eterproto-cli --version and the GUI's Help > About.
set(ETERPROTO_AUTHOR "martysama0134")
set(ETERPROTO_URL "https://github.com/martysama0134/EterProtoRemix")
set(ETERPROTO_COPYRIGHT "Copyright (C) 2026 ${ETERPROTO_AUTHOR}")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(lzokay CONFIG REQUIRED)
find_path(DOCTEST_INCLUDE_DIR doctest/doctest.h REQUIRED)

add_library(eterproto INTERFACE)
target_include_directories(eterproto INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_link_libraries(eterproto INTERFACE lzokay::lzokay)
if (MSVC)
  target_compile_options(eterproto INTERFACE /W4 /permissive- /Zc:__cplusplus /utf-8)
endif()

# Icon + version info for a shipped exe; description and name are its FileDescription and file name.
set(ETERPROTO_ICON ${CMAKE_CURRENT_SOURCE_DIR}/resources/eterproto.ico)
function(eterproto_add_resources target description name)
  set(ETERPROTO_RC_DESCRIPTION ${description})
  set(ETERPROTO_RC_NAME ${name})
  set(rc ${CMAKE_CURRENT_BINARY_DIR}/rc/${target}.rc)
  configure_file(${CMAKE_CURRENT_SOURCE_DIR}/resources/eterproto.rc.in ${rc} @ONLY)
  target_sources(${target} PRIVATE ${rc})
  set_property(SOURCE ${rc} APPEND PROPERTY OBJECT_DEPENDS ${ETERPROTO_ICON})
endfunction()

# Files compiled into the exes as C byte lists ("0x..,0x..,"), so a bare exe has them.
function(eterproto_bytes file out)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${file})
  file(READ ${file} hex HEX)
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
  string(REGEX REPLACE "((0x..,){32})" "\\1\n" bytes "${bytes}")
  set(${out} "${bytes}" PARENT_SCOPE)
endfunction()

# The agent skill (app/Skill.cpp includes it).
set(ETERPROTO_SKILL ${CMAKE_CURRENT_SOURCE_DIR}/package/eterproto.skill.md)
eterproto_bytes(${ETERPROTO_SKILL} skill_bytes)
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/embed/SkillText.inc CONTENT "${skill_bytes}\n" @ONLY)

# The shipped profiles, one byte list each plus a name table (app/Profiles.cpp includes it).
file(GLOB ETERPROTO_PROFILE_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/schemas/*.json)
list(FILTER ETERPROTO_PROFILE_FILES EXCLUDE REGEX ".*/eterproto\\.schema\\.json$")
set(profile_arrays "")
set(profile_table "")
foreach(profile_file ${ETERPROTO_PROFILE_FILES})
  get_filename_component(profile_name ${profile_file} NAME_WLE)
  string(MAKE_C_IDENTIFIER "kProfile_${profile_name}" profile_id)
  eterproto_bytes(${profile_file} profile_bytes)
  string(APPEND profile_arrays "constexpr unsigned char ${profile_id}[] = {\n${profile_bytes}\n};\n")
  string(APPEND profile_table "    { \"${profile_name}\", ${profile_id}, sizeof(${profile_id}) },\n")
endforeach()
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/embed/ProfilesText.inc
  CONTENT "${profile_arrays}constexpr BuiltinProfile kBuiltinProfiles[] = {\n${profile_table}};\n" @ONLY)

# The GUI's fonts (gui/fonts, made by tools/fonts.py), one byte list each (gui/Fonts.cpp includes it).
file(GLOB ETERPROTO_FONT_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/gui/fonts/*.ttf)
set(font_arrays "")
foreach(font_file ${ETERPROTO_FONT_FILES})
  get_filename_component(font_name ${font_file} NAME_WLE)
  string(MAKE_C_IDENTIFIER "kFont_${font_name}" font_id)
  eterproto_bytes(${font_file} font_bytes)
  string(APPEND font_arrays "constexpr unsigned char ${font_id}[] = {\n${font_bytes}\n};\n")
endforeach()
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/embed/FontsData.inc CONTENT "${font_arrays}" @ONLY)

file(GLOB ETERPROTO_APP_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/app/*.cpp)
list(FILTER ETERPROTO_APP_SOURCES EXCLUDE REGEX ".*/main\\.cpp$")
add_library(eterproto_app_core STATIC ${ETERPROTO_APP_SOURCES})
target_include_directories(eterproto_app_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/app)
target_include_directories(eterproto_app_core PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/embed)
# Snappy (MCSP blocks of the r199 and r207 clients) is for the tools only; the server kit (eterproto INTERFACE) never needs it.
find_package(Snappy CONFIG REQUIRED)
target_link_libraries(eterproto_app_core PUBLIC eterproto Snappy::snappy)
target_compile_definitions(eterproto_app_core PRIVATE _CRT_SECURE_NO_WARNINGS)
target_compile_definitions(eterproto_app_core PUBLIC ETERPROTO_VERSION="${PROJECT_VERSION}"
  ETERPROTO_AUTHOR="${ETERPROTO_AUTHOR}" ETERPROTO_URL="${ETERPROTO_URL}" ETERPROTO_COPYRIGHT="${ETERPROTO_COPYRIGHT}")

file(GLOB ETERPROTO_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp)
add_executable(eterproto_tests ${ETERPROTO_TESTS})
target_include_directories(eterproto_tests PRIVATE ${DOCTEST_INCLUDE_DIR})
# doctest forward-declares std types, which the VS 18 STL rejects.
target_compile_definitions(eterproto_tests PRIVATE DOCTEST_CONFIG_USE_STD_HEADERS)
target_link_libraries(eterproto_tests PRIVATE eterproto eterproto_app_core)

add_executable(eterproto_cli ${CMAKE_CURRENT_SOURCE_DIR}/app/main.cpp)
set_target_properties(eterproto_cli PROPERTIES OUTPUT_NAME eterproto-cli)
target_link_libraries(eterproto_cli PRIVATE eterproto_app_core)
eterproto_add_resources(eterproto_cli "EterProto ReMIX CLI" eterproto-cli)
# --help points agents at the skill file next to the exe, as in the package.
add_custom_command(TARGET eterproto_cli POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different ${ETERPROTO_SKILL} $<TARGET_FILE_DIR:eterproto_cli>/eterproto.skill.md
  VERBATIM)

set(ETERPROTO_FIXTURE ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixture/fixture.json)
set(ETERPROTO_GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/gen)
add_custom_command(
  OUTPUT ${ETERPROTO_GEN_DIR}/FixtureItem.gen.h
  COMMAND ${CMAKE_COMMAND} -E make_directory ${ETERPROTO_GEN_DIR}
  COMMAND $<TARGET_FILE:eterproto_cli> gen item --schema ${ETERPROTO_FIXTURE} --struct ItemServer --bind FixtureServerItem --out ${ETERPROTO_GEN_DIR}/FixtureItem.gen.h
  DEPENDS eterproto_cli ${ETERPROTO_FIXTURE}
  VERBATIM)
add_custom_target(eterproto_fixture_gen DEPENDS ${ETERPROTO_GEN_DIR}/FixtureItem.gen.h)

add_library(eterproto_noexcept_check OBJECT ${CMAKE_CURRENT_SOURCE_DIR}/tests/noexcept/NoExceptCheck.cpp)
target_include_directories(eterproto_noexcept_check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixture ${ETERPROTO_GEN_DIR})
if (MSVC)
  target_compile_options(eterproto_noexcept_check PRIVATE /EHs-c- /GR- /we4530 /W4 /permissive-)
  target_compile_definitions(eterproto_noexcept_check PRIVATE _HAS_EXCEPTIONS=0)
endif()
add_dependencies(eterproto_noexcept_check eterproto_fixture_gen)

target_include_directories(eterproto_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixture ${ETERPROTO_GEN_DIR})
target_compile_definitions(eterproto_tests PRIVATE ETERPROTO_EXE="$<TARGET_FILE:eterproto_cli>" ETERPROTO_FIXTURE="${ETERPROTO_FIXTURE}" ETERPROTO_GEN_HEADER="${ETERPROTO_GEN_DIR}/FixtureItem.gen.h")
add_dependencies(eterproto_tests eterproto_cli eterproto_fixture_gen eterproto_noexcept_check)
target_compile_definitions(eterproto_tests PRIVATE ETERPROTO_REFERENCE_SCHEMA="${CMAKE_CURRENT_SOURCE_DIR}/schemas/r156.json"
  ETERPROTO_SERVER_KIT_SCHEMA="${CMAKE_CURRENT_SOURCE_DIR}/integration/server/server-kit.json")

find_package(imgui CONFIG REQUIRED)
file(GLOB ETERPROTO_GUI_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/gui/*.cpp)
add_executable(eterproto_gui WIN32 ${ETERPROTO_GUI_SOURCES})
set_target_properties(eterproto_gui PROPERTIES OUTPUT_NAME eterproto-gui)
target_compile_definitions(eterproto_gui PRIVATE _CRT_SECURE_NO_WARNINGS UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_include_directories(eterproto_gui PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/embed)
target_link_libraries(eterproto_gui PRIVATE eterproto_app_core imgui::imgui d3d11 dxgi d3dcompiler ole32 shell32 uuid windowscodecs)
eterproto_add_resources(eterproto_gui "EterProto ReMIX GUI" eterproto-gui)

add_executable(eterproto_dumpdiff ${CMAKE_CURRENT_SOURCE_DIR}/legacy/DumpDiff.cpp)
target_link_libraries(eterproto_dumpdiff PRIVATE eterproto_app_core)
