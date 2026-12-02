cmake_minimum_required(VERSION 3.22)
project(SwellEngine VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ONNX Runtime (MIT): ThirdParty/onnxruntime/include (headers) and ThirdParty/onnxruntime/lib
# (onnxruntime.dll + .lib on Windows, libonnxruntime.dylib on macOS). See Documentation/MAC.md.
set(ONNXRUNTIME_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../ThirdParty/onnxruntime" CACHE PATH "ONNX Runtime root (include/, lib/)")
if(NOT EXISTS "${ONNXRUNTIME_ROOT}/include/onnxruntime_cxx_api.h")
    message(FATAL_ERROR "ONNX Runtime not found in ${ONNXRUNTIME_ROOT} (see Documentation/MAC.md or PHASE2_PLUGIN.md)")
endif()

if(WIN32)
    set(SWELL_ONNXRUNTIME_LIBRARY "${ONNXRUNTIME_ROOT}/lib/onnxruntime.lib")
elseif(APPLE)
    file(GLOB SWELL_ONNXRUNTIME_DYLIBS "${ONNXRUNTIME_ROOT}/lib/libonnxruntime*.dylib")
    if(SWELL_ONNXRUNTIME_DYLIBS)
        list(GET SWELL_ONNXRUNTIME_DYLIBS 0 SWELL_ONNXRUNTIME_LIBRARY)
    endif()
else()
    set(SWELL_ONNXRUNTIME_LIBRARY "${ONNXRUNTIME_ROOT}/lib/libonnxruntime.so")
endif()
if(NOT EXISTS "${SWELL_ONNXRUNTIME_LIBRARY}")
    message(FATAL_ERROR "ONNX Runtime library not found in ${ONNXRUNTIME_ROOT}/lib")
endif()

# OpenMP speeds up the scan kernel and the residual split. Apple's clang has none by default:
# the code still builds and runs without it, on fewer cores.
find_package(OpenMP)

add_library(swell_engine STATIC
    native/swell_scan.c
    src/IsolatorEngine.cpp
    src/PhaseMatch.cpp
    src/ResidualSplit.cpp)
target_include_directories(swell_engine PUBLIC include PRIVATE src "${ONNXRUNTIME_ROOT}/include")
target_link_libraries(swell_engine PUBLIC "${SWELL_ONNXRUNTIME_LIBRARY}")
if(OpenMP_CXX_FOUND AND OpenMP_C_FOUND)
    target_link_libraries(swell_engine PUBLIC OpenMP::OpenMP_CXX OpenMP::OpenMP_C)
endif()
if(MSVC)
    target_compile_options(swell_engine PRIVATE /W4 /arch:AVX2)
    set_source_files_properties(native/swell_scan.c PROPERTIES COMPILE_OPTIONS "/fp:fast")
endif()

add_executable(swell_split_cli cli/main.cpp)
target_link_libraries(swell_split_cli PRIVATE swell_engine)
if(WIN32)
    add_custom_command(TARGET swell_split_cli POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${ONNXRUNTIME_ROOT}/lib/onnxruntime.dll" "${ONNXRUNTIME_ROOT}/lib/onnxruntime_providers_shared.dll"
            $<TARGET_FILE_DIR:swell_split_cli>)
endif()
