@echo off
rem SaveBoost - build with the Visual Studio 2022 Build Tools (32 bit, like Gothic2.exe)
setlocal
rem Another place of vcvars32.bat: set VCVARS before the call.
if not defined VCVARS set "VCVARS=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars32.bat"
if not exist "%VCVARS%" goto novc
call "%VCVARS%" >nul || exit /b 1
cd /d "%~dp0"
if not exist obj mkdir obj
if not exist bin mkdir bin

set CFLAGS=/nologo /O2 /MT /EHsc /std:c++17 /utf-8 /W3 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /D_CRT_SECURE_NO_WARNINGS

cl %CFLAGS% /LD /Foobj\ /Fe:bin\SaveBoost.dll src\dll\saveboost.cpp src\dll\saveio.cpp src\dll\clone.cpp src\dll\hook.cpp src\dll\util.cpp src\dll\loadfast.cpp /link /DLL /IMPLIB:obj\SaveBoost.lib /MAP:obj\SaveBoost.map kernel32.lib user32.lib
if errorlevel 1 exit /b 1

rem Gothic I (GothicMod.exe 1.08k_mod, also Othello): the same sources with engine_g1.h and its own load fixes
if not exist obj\g1 mkdir obj\g1
cl %CFLAGS% /DSB_G1 /LD /Foobj\g1\ /Fe:bin\SaveBoostG1.dll src\dll\saveboost.cpp src\dll\saveio.cpp src\dll\clone.cpp src\dll\hook.cpp src\dll\util.cpp src\dll\loadfast_g1.cpp /link /DLL /IMPLIB:obj\g1\SaveBoost.lib /MAP:obj\g1\SaveBoost.map kernel32.lib user32.lib
if errorlevel 1 exit /b 1

cl %CFLAGS% /Foobj\ /Fe:bin\SaveBoostLauncher.exe src\launcher\launcher.cpp /link /SUBSYSTEM:WINDOWS kernel32.lib user32.lib shell32.lib
if errorlevel 1 exit /b 1

if not exist bin\SaveBoost.ini copy /y config\SaveBoost.ini bin\SaveBoost.ini >nul
powershell -NoProfile -ExecutionPolicy Bypass -File tools\package.ps1
if errorlevel 1 exit /b 1
echo BUILD OK
exit /b 0

:novc
echo vcvars32.bat not found: "%VCVARS%"
exit /b 1
