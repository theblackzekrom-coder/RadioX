@echo off
rem Builds bridge\bin\probe\desktop_probe.exe (no game required).
rem Run from a "x64 Native Tools Command Prompt for VS 2022".
setlocal
set BRIDGE=%~dp0..
set OUT=%BRIDGE%\bin\probe
if not exist "%OUT%" mkdir "%OUT%"
powershell -NoProfile -ExecutionPolicy Bypass -File "%BRIDGE%\..\scripts\gen-version.ps1" -Out "%OUT%\gen\version_generated.h" || exit /b 1
cl /nologo /std:c++20 /permissive- /EHsc /O2 /MT /W3 ^
  /DWIN32_LEAN_AND_MEAN /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS ^
  /I"%BRIDGE%\vendor" /I"%OUT%\gen" /Fo"%OUT%\\" /Fe"%OUT%\desktop_probe.exe" ^
  "%BRIDGE%\tools\desktop_probe.cpp" ^
  "%BRIDGE%\src\tidal_source.cpp" "%BRIDGE%\src\source_manager.cpp" ^
  "%BRIDGE%\src\bridge_state.cpp" "%BRIDGE%\src\options.cpp" ^
  "%BRIDGE%\src\log_file.cpp" "%BRIDGE%\src\server.cpp" ^
  "%BRIDGE%\src\spotify_oauth.cpp" "%BRIDGE%\src\local_file_source.cpp" ^
  "%BRIDGE%\src\radio_source.cpp" "%BRIDGE%\src\game_profile.cpp" ^
  "%BRIDGE%\src\haptics_hook.cpp" "%BRIDGE%\src\haptics_wgi.cpp" "%BRIDGE%\src\controller_detect.cpp" "%BRIDGE%\src\dualsense_audio.cpp" "%BRIDGE%\src\rattle_controller.cpp" "%BRIDGE%\src\rattle_engine.cpp" ^
  "%BRIDGE%\src\car_table.cpp" "%BRIDGE%\src\camera_tracker.cpp" ^
  "%BRIDGE%\src\forza_dataout.cpp" "%BRIDGE%\src\transport.cpp" ^
  "%BRIDGE%\src\guard.cpp" "%BRIDGE%\src\safety.cpp" ^
  "%BRIDGE%\src\audio_apps.cpp" "%BRIDGE%\src\app_follow.cpp" ^
  "%BRIDGE%\src\hud_model.cpp" "%BRIDGE%\src\server_live.cpp" ^
  "%BRIDGE%\src\debug_bundle.cpp" "%BRIDGE%\src\lan_access.cpp" ^
  "%BRIDGE%\src\server_system.cpp" "%BRIDGE%\src\input_pump.cpp" ^
  /link runtimeobject.lib ole32.lib setupapi.lib ole32.lib mmdevapi.lib runtimeobject.lib winhttp.lib crypt32.lib ^
  bcrypt.lib ws2_32.lib shell32.lib user32.lib mfplat.lib mfreadwrite.lib ^
  mfuuid.lib winmm.lib oleaut32.lib advapi32.lib
exit /b %errorlevel%
