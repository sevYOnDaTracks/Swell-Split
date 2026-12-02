cmake_minimum_required(VERSION 3.22)
project(SwellEngine VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ONNX Runtime (MIT) - headers and Windows x64 binaries extracted from the official NuGet package.
set(ONNXRUNTIME_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../ThirdParty/onnxruntime" CACHE PATH "ONNX Runtime root (include/, lib/)")
if(NOT EXISTS "${ONNXRUNTIME_ROOT}/include/onnxruntime_cxx_api.h")
    message(FATAL_ERROR "ONNX Runtime not found in ${ONNXRUNTIME_ROOT} (see Documentation/BUILD.md)")
endif()

find_package(OpenMP REQUIRED)

add_library(swell_engine STATIC
    native/swell_scan.c
    src/IsolatorEngine.cpp
    src/PhaseMatch.cpp
    src/ResidualSplit.cpp)
target_include_directories(swell_engine PUBLIC include PRIVATE src "${ONNXRUNTIME_ROOT}/include")
target_link_libraries(swell_engine PUBLIC "${ONNXRUNTIME_ROOT}/lib/onnxruntime.lib" OpenMP::OpenMP_CXX OpenMP::OpenMP_C)
if(MSVC)
    target_compile_options(swell_engine PRIVATE /W4 /arch:AVX2)
    set_source_files_properties(native/swell_scan.c PROPERTIES COMPILE_OPTIONS "/fp:fast")
endif()

add_executable(swell_split_cli cli/main.cpp)
target_link_libraries(swell_split_cli PRIVATE swell_engine)
add_custom_command(TARGET swell_split_cli POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${ONNXRUNTIME_ROOT}/lib/onnxruntime.dll" "${ONNXRUNTIME_ROOT}/lib/onnxruntime_providers_shared.dll"
        $<TARGET_FILE_DIR:swell_split_cli>)
