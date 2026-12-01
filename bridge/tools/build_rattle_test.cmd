@echo off
rem Builds bridge\bin\probe\rattle_test.exe (no game required).
rem Run from a "x64 Native Tools Command Prompt for VS 2022".
setlocal
set BRIDGE=%~dp0..
set OUT=%BRIDGE%\bin\probe\rattle
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++20 /permissive- /EHsc /O2 /MT /W3 ^
  /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS ^
  /Fo"%OUT%\\" /Fe"%OUT%\\..\rattle_test.exe" ^
  "%BRIDGE%\tools\rattle_test.cpp" "%BRIDGE%\src\rattle_engine.cpp" ^
  "%BRIDGE%\src\rattle_controller.cpp" "%BRIDGE%\src\log_file.cpp" ^
  "%BRIDGE%\src\car_table.cpp" "%BRIDGE%\src\camera_tracker.cpp" ^
  "%BRIDGE%\src\options.cpp" "%BRIDGE%\src\transport.cpp" ^
  /link user32.lib
exit /b %errorlevel%
