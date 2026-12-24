# Super Robot Taisen 64 for the Nintendo 3DS (rt64-3ds), from the original
# game's code as srw64-recomp's generator recompiles it (SRW64_VANILLA=1).
cmake_minimum_required(VERSION 3.20)
project(SRW64_3DS LANGUAGES C CXX ASM)

set(G_ROOT "${CMAKE_CURRENT_LIST_DIR}/../..")
set(G_GEN "${G_ROOT}/build/recomp/cpu-bound/generated")
set(RT64_3DS_DIR "${G_ROOT}/lib/rt64-3ds" CACHE PATH "rt64-3ds checkout")
set(RT64_3DS_NMR_DIR "${G_ROOT}/lib/N64ModernRuntime")
add_subdirectory("${RT64_3DS_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/rt64-3ds")

file(GLOB FUNC_SOURCES CONFIGURE_DEPENDS "${G_GEN}/funcs_*.c")
list(FILTER FUNC_SOURCES EXCLUDE REGEX "funcs_movie\\.c$")
add_library(RecompiledFuncs STATIC ${FUNC_SOURCES} "${G_GEN}/lookup.cpp")
target_include_directories(RecompiledFuncs PRIVATE
    "${G_GEN}" "${CMAKE_CURRENT_LIST_DIR}"
    "${RT64_3DS_NMR_DIR}/N64Recomp/include" "${RT64_3DS_NMR_DIR}/ultramodern/include" "${RT64_3DS_NMR_DIR}/librecomp/include")
target_compile_options(RecompiledFuncs PRIVATE
    -O2 -fno-strict-aliasing -w -Wno-implicit-function-declaration -Wno-error=implicit-function-declaration
    -fexceptions -funwind-tables
    -include "${CMAKE_CURRENT_LIST_DIR}/srw64_host_protos.h")

add_executable(SRW64_3DS
    main_3ds.cpp
    recomp_api_3ds.cpp
    overlays_3ds.cpp
    speed_3ds.cpp
    english/english_3ds.cpp
    english/english_data.S
    "${G_ROOT}/build/recomp/audio-probe/audio.cpp")
# English text (english/README.txt): english.bin is linked into the program.
set_source_files_properties(english/english_data.S PROPERTIES COMPILE_OPTIONS "-Wa,-I${CMAKE_CURRENT_LIST_DIR}/english")
target_include_directories(SRW64_3DS PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}" "${G_GEN}"
    "${RT64_3DS_NMR_DIR}/N64Recomp/include" "${RT64_3DS_NMR_DIR}/thirdparty")
target_compile_options(SRW64_3DS PRIVATE -O2 -Wno-unused-parameter)
set_source_files_properties("${G_ROOT}/build/recomp/audio-probe/audio.cpp" PROPERTIES COMPILE_OPTIONS "-O3;-fno-strict-aliasing")
target_link_libraries(SRW64_3DS PRIVATE
    recomp_3ds rt64_3ds RecompiledFuncs ultramodern librecomp citro3d ctru m)
target_link_options(SRW64_3DS PRIVATE "-Wl,-Map,${CMAKE_CURRENT_BINARY_DIR}/SRW64_3DS.map")

set(G_VERSION "v1.0")
set(G_TITLE "Super Robot Taisen 64")
set(G_DESCRIPTION "Super Robot Taisen 64 for 3DS ${G_VERSION} - native port")
add_3dsx(SRW64_3DS TITLE "${G_TITLE}" DESCRIPTION "${G_DESCRIPTION}"
         ICON "${CMAKE_CURRENT_LIST_DIR}/icon.png")
include("${RT64_3DS_DIR}/cmake/Cia.cmake")
add_cia(SRW64_3DS RSF "${RT64_3DS_DIR}/cia/template.rsf" TITLE "${G_TITLE}" PRODUCT "SRW64-3DS" UNIQUEID 0xF8C67
        ICON "${CMAKE_CURRENT_LIST_DIR}/icon.png" DESCRIPTION "${G_DESCRIPTION}" AUTHOR "${G_VERSION}"
        BANNER_PNG "${CMAKE_CURRENT_LIST_DIR}/banner.png" BANNER_WAV "${CMAKE_CURRENT_LIST_DIR}/banner.wav"
        OLD3DS_MODE 80MB)
