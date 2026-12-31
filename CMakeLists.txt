cmake_minimum_required(VERSION 3.20)
project(HdriOrb VERSION 1.0.0 LANGUAGES C CXX RC)

if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "HDRI Orb needs MSVC and an x64 toolchain (see build.ps1)")
endif()

# Everything is linked statically: a shell extension must not depend on a runtime being installed.
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreaded)
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)

foreach(opt OPENEXR_INSTALL OPENEXR_INSTALL_TOOLS OPENEXR_BUILD_TOOLS OPENEXR_BUILD_EXAMPLES
            OPENEXR_INSTALL_PKG_CONFIG IMATH_INSTALL IMATH_INSTALL_PKG_CONFIG)
  set(${opt} OFF CACHE BOOL "" FORCE)
endforeach()
set(OPENEXR_FORCE_INTERNAL_IMATH ON CACHE BOOL "" FORCE)
set(OPENEXR_FORCE_INTERNAL_DEFLATE ON CACHE BOOL "" FORCE)

include(FetchContent)
FetchContent_Declare(openexr
  GIT_REPOSITORY https://github.com/AcademySoftwareFoundation/openexr.git
  GIT_TAG v3.3.17
  GIT_SHALLOW ON)
FetchContent_MakeAvailable(openexr)

find_program(FXC fxc REQUIRED)
set(GEN ${CMAKE_CURRENT_BINARY_DIR}/gen)
file(MAKE_DIRECTORY ${GEN})
foreach(stage vs ps)
  add_custom_command(OUTPUT ${GEN}/${stage}.h
    COMMAND ${FXC} /nologo /T ${stage}_5_0 /E ${stage} /Vn g_${stage} /Fh ${GEN}/${stage}.h
            ${CMAKE_CURRENT_SOURCE_DIR}/src/Viewer.hlsl
    DEPENDS src/Viewer.hlsl VERBATIM)
endforeach()

function(version_resource out name type desc)
  set(RC_NAME ${name})
  set(RC_TYPE ${type})
  set(RC_DESC ${desc})
  configure_file(src/version.rc.in ${GEN}/${name}.rc @ONLY)
  set(${out} ${GEN}/${name}.rc PARENT_SCOPE)
endfunction()

add_library(HdriOrbCommon INTERFACE)
target_compile_definitions(HdriOrbCommon INTERFACE UNICODE _UNICODE NOMINMAX)
target_compile_options(HdriOrbCommon INTERFACE $<$<COMPILE_LANGUAGE:CXX>:/W3 /utf-8 /guard:cf>)
target_link_options(HdriOrbCommon INTERFACE /guard:cf)
target_link_libraries(HdriOrbCommon INTERFACE OpenEXR::OpenEXR shlwapi)

version_resource(SHELL_RC HdriOrbShell.dll VFT_DLL "HDRI Orb thumbnail provider")
add_library(HdriOrbShell SHARED src/HdriOrbShell.cpp src/HdriOrbShell.def ${SHELL_RC})
target_link_libraries(HdriOrbShell PRIVATE HdriOrbCommon)

version_resource(VIEWER_RC HdriOrb.exe VFT_APP "HDRI Orb")
add_executable(HdriOrb WIN32 src/HdriOrb.cpp ${GEN}/vs.h ${GEN}/ps.h ${VIEWER_RC})
target_include_directories(HdriOrb PRIVATE ${GEN})
target_link_libraries(HdriOrb PRIVATE HdriOrbCommon d3d11 dxgi dwmapi comdlg32)

set_target_properties(HdriOrbShell HdriOrb PROPERTIES RUNTIME_OUTPUT_DIRECTORY $<1:${CMAKE_BINARY_DIR}/bin>)
