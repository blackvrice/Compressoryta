@echo off
rem Full Windows verification: build+test every preset, package static/shared, verify consumer. Logs: out\windows\
setlocal
pushd "%~dp0.."
set "B=%CD%\build.cmd"
if not exist out\windows mkdir out\windows
type nul > out\windows\summary.txt
call :run windows-msvc debug
call :run windows-msvc release
call :run windows-msvc-shared debug
call :run windows-msvc-shared release
call :run windows-msvc-minimal debug
call :run windows-msvc-asan debug
for %%P in (windows-msvc windows-msvc-shared) do (
  call "%B%" cmake -DPRESET=%%P -P tools/package.cmake > out\windows\package-%%P.log 2>&1 && (echo PASS package %%P>> out\windows\summary.txt) || (echo FAIL package %%P>> out\windows\summary.txt)
)
call "%B%" cmake "-DPACKAGE_DIR=out/packages/Compressoryta-0.1.0-windows-x64-msvc" -P tools/test_consumer.cmake > out\windows\consumer-static.log 2>&1 && (echo PASS consumer static>> out\windows\summary.txt) || (echo FAIL consumer static>> out\windows\summary.txt)
call "%B%" cmake "-DPACKAGE_DIR=out/packages/Compressoryta-0.1.0-windows-x64-msvc-shared" -P tools/test_consumer.cmake > out\windows\consumer-shared.log 2>&1 && (echo PASS consumer shared>> out\windows\summary.txt) || (echo FAIL consumer shared>> out\windows\summary.txt)
exit /b 0
:run
set LOG=out\windows\%1-%2.log
call "%B%" --preset %1 > %LOG% 2>&1 || (echo FAIL configure %1>> out\windows\summary.txt & exit /b 0)
call "%B%" --build --preset %1-%2 >> %LOG% 2>&1 || (echo FAIL build %1-%2>> out\windows\summary.txt & exit /b 0)
call "%B%" ctest --preset %1-%2 --output-on-failure >> %LOG% 2>&1 && (echo PASS %1-%2>> out\windows\summary.txt) || (echo FAIL test %1-%2>> out\windows\summary.txt)
exit /b 0
