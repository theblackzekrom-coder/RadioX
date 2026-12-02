@echo off
rem Builds bridge\bin\probe\cabin_test.exe (no game required).
setlocal
set BRIDGE=%~dp0..
set OUT=%BRIDGE%\bin\probe\cabin
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /std:c++20 /permissive- /EHsc /O2 /MT /W3 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS ^
  /Fo"%OUT%\\" /Fe"%OUT%\\..\cabin_test.exe" "%BRIDGE%\tools\cabin_test.cpp"
