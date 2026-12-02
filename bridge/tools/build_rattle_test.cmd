@echo off
rem Builds bridge\bin\probe\rattle_test.exe and safety_test.exe (no game
rem required).
rem Run from a "x64 Native Tools Command Prompt for VS 2022".
setlocal
set BRIDGE=%~dp0..
set OUT=%BRIDGE%\bin\probe\rattle
if not exist "%OUT%" mkdir "%OUT%"
powershell -NoProfile -ExecutionPolicy Bypass -File "%BRIDGE%\..\scripts\gen-version.ps1" -Out "%OUT%\gen\version_generated.h" || exit /b 1
cl /nologo /std:c++20 /permissive- /EHsc /O2 /MT /W3 ^
  /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS ^
  /I"%OUT%\gen" /Fo"%OUT%\\" /Fe"%OUT%\\..\rattle_test.exe" ^
  "%BRIDGE%\tools\rattle_test.cpp" "%BRIDGE%\src\rattle_engine.cpp" ^
  "%BRIDGE%\src\haptics_hook.cpp" "%BRIDGE%\src\haptics_wgi.cpp" "%BRIDGE%\src\controller_detect.cpp" "%BRIDGE%\src\dualsense_audio.cpp" "%BRIDGE%\src\rattle_controller.cpp" "%BRIDGE%\src\log_file.cpp" ^
  "%BRIDGE%\src\car_table.cpp" "%BRIDGE%\src\camera_tracker.cpp" ^
  "%BRIDGE%\src\options.cpp" "%BRIDGE%\src\transport.cpp" ^
  "%BRIDGE%\src\app_follow.cpp" "%BRIDGE%\src\hud_model.cpp" ^
  "%BRIDGE%\src\guard.cpp" "%BRIDGE%\src\safety.cpp" ^
  "%BRIDGE%\src\debug_bundle.cpp" "%BRIDGE%\src\lan_access.cpp" ^
  /link runtimeobject.lib ole32.lib setupapi.lib user32.lib bcrypt.lib iphlpapi.lib ws2_32.lib
if errorlevel 1 exit /b 1
rem Safety, input, access and diagnostics checks.
set SAFE=%BRIDGE%\bin\probe\safety
if not exist "%SAFE%" mkdir "%SAFE%"
cl /nologo /std:c++20 /permissive- /EHsc /O2 /MT /W3 ^
  /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS ^
  /I"%OUT%\gen" /Fo"%SAFE%\\" /Fe"%SAFE%\\..\safety_test.exe" ^
  "%BRIDGE%\tools\safety_test.cpp" "%BRIDGE%\src\guard.cpp" ^
  "%BRIDGE%\src\safety.cpp" "%BRIDGE%\src\debug_bundle.cpp" ^
  "%BRIDGE%\src\lan_access.cpp" "%BRIDGE%\src\input_pump.cpp" ^
  "%BRIDGE%\src\forza_dataout.cpp" "%BRIDGE%\src\log_file.cpp" ^
  "%BRIDGE%\src\options.cpp" "%BRIDGE%\src\camera_tracker.cpp" ^
  "%BRIDGE%\src\app_follow.cpp" "%BRIDGE%\src\hud_model.cpp" ^
  "%BRIDGE%\src\car_table.cpp" "%BRIDGE%\src\haptics_hook.cpp" "%BRIDGE%\src\haptics_wgi.cpp" "%BRIDGE%\src\controller_detect.cpp" "%BRIDGE%\src\dualsense_audio.cpp" "%BRIDGE%\src\rattle_controller.cpp" ^
  "%BRIDGE%\src\rattle_engine.cpp" "%BRIDGE%\src\transport.cpp" ^
  /link runtimeobject.lib ole32.lib setupapi.lib user32.lib ws2_32.lib bcrypt.lib iphlpapi.lib advapi32.lib
if errorlevel 1 exit /b 1
rem Source following, HUD and live API checks.
set HUD=%BRIDGE%\bin\probe\hud
if not exist "%HUD%" mkdir "%HUD%"
cl /nologo /std:c++20 /permissive- /EHsc /O2 /MT /W3 ^
  /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS ^
  /I"%OUT%\gen" /Fo"%HUD%\\" /Fe"%HUD%\\..\hud_test.exe" ^
  "%BRIDGE%\tools\hud_test.cpp" "%BRIDGE%\src\app_follow.cpp" ^
  "%BRIDGE%\src\hud_model.cpp" "%BRIDGE%\src\hud_overlay.cpp" ^
  "%BRIDGE%\src\guard.cpp" "%BRIDGE%\src\safety.cpp" ^
  "%BRIDGE%\src\options.cpp" "%BRIDGE%\src\log_file.cpp" ^
  "%BRIDGE%\src\camera_tracker.cpp" "%BRIDGE%\src\lan_access.cpp" ^
  /link runtimeobject.lib ole32.lib setupapi.lib user32.lib ole32.lib bcrypt.lib iphlpapi.lib ws2_32.lib
if errorlevel 1 exit /b 1
rem The pretend music player for the "Any app" test.
cl /nologo /std:c++20 /EHsc /O2 /MT /W3 /Fo"%SAFE%\\player.obj" ^
  /Fe"%SAFE%\\..\radiox_test_player.exe" "%BRIDGE%\..\tests\anyapp\player.cpp"
if errorlevel 1 exit /b 1
rem The stand-in process for the DLL smoke test.
cl /nologo /std:c++20 /EHsc /O2 /MT /W3 /Fo"%SAFE%\\host.obj" ^
  /Fe"%SAFE%\\..\dll_host.exe" "%BRIDGE%\..\tests\dll\host.cpp" /link runtimeobject.lib ole32.lib setupapi.lib user32.lib
exit /b %errorlevel%
