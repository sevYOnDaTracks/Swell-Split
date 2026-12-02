@echo off
rem Builds swell_scan.dll (scan kernel) and swell_ort_ops.dll (ONNX Runtime custom op).
rem Usage: build.bat "<Visual Studio install dir>"
call "%~1\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /O2 /arch:AVX2 /fp:fast /openmp /LD swell_scan.c /Fe:swell_scan.dll || exit /b 1
cl /nologo /O2 /arch:AVX2 /fp:fast /openmp /c swell_scan.c /Fo:swell_scan_static.obj || exit /b 1
cl /nologo /O2 /EHsc /std:c++20 /openmp /LD /I..\..\ThirdParty\onnxruntime\include swell_ort_ops.cpp swell_scan_static.obj /Fe:swell_ort_ops.dll || exit /b 1
