@echo off
rem Builds reshade\bin\SpotifyRadioRattle.addon64.
rem Run from a "x64 Native Tools Command Prompt for VS 2022".
rem Needs the ReShade headers (https://github.com/crosire/reshade, tag v6.8.0),
rem cloned next to this repository or pointed to by RESHADE_SDK.
setlocal
set ROOT=%~dp0..
if "%RESHADE_SDK%"=="" set RESHADE_SDK=%ROOT%\..\..\reshade-sdk
if not exist "%RESHADE_SDK%\include\reshade.hpp" (
  echo ReShade headers not found in "%RESHADE_SDK%"
  exit /b 1
)
if not exist "%ROOT%\bin\obj" mkdir "%ROOT%\bin\obj"
cl /nologo /std:c++20 /permissive- /EHsc /O2 /MT /W3 /LD ^
  /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
  /I"%RESHADE_SDK%\include" /Fo"%ROOT%\bin\obj\\" ^
  /Fe"%ROOT%\bin\SpotifyRadioRattle.addon64" ^
  "%~dp0rattle_addon.cpp" /link /IMPLIB:"%ROOT%\bin\obj\rattle_addon.lib" ^
  kernel32.lib user32.lib psapi.lib
exit /b %errorlevel%
