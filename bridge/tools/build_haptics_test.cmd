@echo off
rem Builds bridge\bin\probe\haptics_test.exe (no game or controller required).
rem Run from a "x64 Native Tools Command Prompt for VS 2022".
setlocal
set BRIDGE=%~dp0..
set OUT=%BRIDGE%\bin\probe\haptics
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++20 /permissive- /EHsc /O2 /MT /W3 ^
  /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS ^
  /Fo"%OUT%\\" /Fe"%OUT%\..\haptics_test.exe" ^
  "%BRIDGE%\tools\haptics_test.cpp" "%BRIDGE%\src\haptics_hook.cpp" "%BRIDGE%\src\haptics_wgi.cpp" "%BRIDGE%\src\controller_detect.cpp" ^
  /link runtimeobject.lib setupapi.lib user32.lib xinput.lib psapi.lib
