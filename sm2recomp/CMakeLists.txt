cmake_minimum_required(VERSION 3.20)

# Spider-Man 2 (Xbox, 2004) - static recompilation, macOS/Linux host.
# Derived from XboxRecomp's templates/new-game, with a POSIX main instead of
# the Win32 one. The game files (default.xbe + data/) are the user's own disc,
# unpacked into game/ and never redistributed.

project(sm2recomp C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX)

set(XBOXRECOMP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../upstream/XboxRecomp" CACHE PATH
    "Path to the xboxrecomp toolkit root directory")
add_subdirectory(${XBOXRECOMP_DIR} ${CMAKE_BINARY_DIR}/xboxrecomp)

# src/recomp/gen by default; src/recomp/gen_icount for the build that counts
# executed x86 instructions (tools/icount_instrument.py).
set(SM2_GEN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/recomp/gen" CACHE PATH
    "Directory holding the lifted C")
file(GLOB RECOMP_GEN_SOURCES CONFIGURE_DEPENDS "${SM2_GEN_DIR}/*.c")

add_executable(${PROJECT_NAME}
    src/main_posix.c
    src/recomp_manual.c
    ${RECOMP_GEN_SOURCES}
)

target_link_libraries(${PROJECT_NAME} PRIVATE xboxrecomp)

target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/recomp
    ${SM2_GEN_DIR}
    ${XBOXRECOMP_DIR}/include
    ${XBOXRECOMP_DIR}/include/xbox
    ${XBOXRECOMP_DIR}/src
)

# Generated chunks are whole programs rewritten as C; keep warnings that only
# restate the lifter's style quiet so real ones stay visible.
set_source_files_properties(${RECOMP_GEN_SOURCES} PROPERTIES COMPILE_OPTIONS
    "-Wno-unused-label;-Wno-unused-variable;-Wno-unused-but-set-variable;-Wno-parentheses-equality;-Wno-constant-logical-operand")
