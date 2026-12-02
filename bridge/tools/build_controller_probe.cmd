@echo off
rem Builds bridge\bin\probe\controller_probe.exe (no game required).
setlocal
set BRIDGE=%~dp0..
set OUT=%BRIDGE%\bin\probe\controller
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++20 /permissive- /EHsc /O2 /MT /W3 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS ^
  /Fo"%OUT%\\" /Fe"%OUT%\..\controller_probe.exe" ^
  "%BRIDGE%\tools\controller_probe.cpp" "%BRIDGE%\src\controller_detect.cpp" "%BRIDGE%\src\dualsense_audio.cpp" ^
  "%BRIDGE%\src\haptics_hook.cpp" "%BRIDGE%\src\haptics_wgi.cpp" ^
  /link runtimeobject.lib ole32.lib setupapi.lib user32.lib
