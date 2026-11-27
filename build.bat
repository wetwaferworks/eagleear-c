@echo off
rem Eagle Ear C build: MSVC only, static CRT (/MT). No MSYS2, MinGW, WSL or
rem redistributables; the outputs import only Windows system DLLs.
rem   build.bat            release build into bin\ (intermediates removed)
rem   set KEEP_OBJ=1       keep obj\ for incremental work
rem /Brepro makes the outputs reproducible: the same sources and toolset give the same SHA256.
rem Run from any prompt: it finds Visual Studio (Build Tools) with vswhere.
setlocal
cd /d %~dp0
rem (the vswhere path is set outside any parenthesised block: "(x86)" would close it)
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
where cl >nul 2>nul && goto :have_cl
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR echo Visual Studio C++ build tools not found& exit /b 1
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
:have_cl
if not exist bin mkdir bin
if not exist obj mkdir obj
if not exist obj\dll mkdir obj\dll

set CF=/nologo /Brepro /std:c17 /experimental:c11atomics /O2 /Oi /Gy /GS /arch:AVX2 /fp:precise /MT /W3 /utf-8 /DNDEBUG /D_CRT_SECURE_NO_WARNINGS /wd4244 /wd4267 /wd4305 /wd4018
set LF=/nologo /Brepro /OPT:REF /OPT:ICF /DYNAMICBASE /NXCOMPAT /INCREMENTAL:NO /DEBUG:NONE
set CORE=core\util.c core\gemm.c core\mel.c core\audio.c core\spm.c core\model.c core\mic_wasapi.c core\dictation.c core\eagle_ear.c
set SYSLIBS=kernel32.lib ole32.lib

rem 1) core library (static) - what eagle_ear_c.exe and a native GUI link
cl %CF% /c %CORE% /Foobj\ || exit /b 1
lib /nologo /OUT:bin\eagle_ear_core.lib obj\util.obj obj\gemm.obj obj\mel.obj obj\audio.obj obj\spm.obj obj\model.obj obj\mic_wasapi.obj obj\dictation.obj obj\eagle_ear.obj || exit /b 1

rem 2) console front end
cl %CF% /c cli\eagle_ear_c.c /Foobj\ || exit /b 1
rc /nologo /fo obj\eagle_ear_c.res cli\eagle_ear_c.rc || exit /b 1
link %LF% /SUBSYSTEM:CONSOLE /OUT:bin\eagle_ear_c.exe obj\eagle_ear_c.obj obj\eagle_ear_c.res bin\eagle_ear_core.lib %SYSLIBS% || exit /b 1

rem 3) unit tests (NTSE parakeet-c's 51, plus 5 more with a model dir)
cl %CF% /c tests\test_units.c /Foobj\ || exit /b 1
link %LF% /SUBSYSTEM:CONSOLE /OUT:bin\eagle_ear_tests.exe obj\test_units.obj bin\eagle_ear_core.lib %SYSLIBS% || exit /b 1

rem 4) numerical identity probe (test tooling)
cl %CF% /Icore /c tools\ee_numdump.c /Foobj\ || exit /b 1
link %LF% /SUBSYSTEM:CONSOLE /OUT:bin\ee_numdump.exe obj\ee_numdump.obj bin\eagle_ear_core.lib %SYSLIBS% || exit /b 1

rem 5) optional DLL with the C ABI in include\eagle_ear.h (EE_USE_DLL in the caller)
cl %CF% /DEE_BUILD_DLL /c %CORE% /Foobj\dll\ || exit /b 1
link %LF% /DLL /OUT:bin\eagle_ear.dll /IMPLIB:bin\eagle_ear_dll.lib obj\dll\*.obj %SYSLIBS% || exit /b 1
if exist bin\eagle_ear_dll.exp del bin\eagle_ear_dll.exp
cl %CF% /c tests\abi_smoke.c /Foobj\ || exit /b 1
link %LF% /SUBSYSTEM:CONSOLE /OUT:bin\eagle_ear_abi_test.exe obj\abi_smoke.obj bin\eagle_ear_dll.lib %SYSLIBS% || exit /b 1

rem 6) desktop app: no console window, tray icon + dictation bar (Windows subsystem)
cl %CF% /c gui\eagle_ear_gui.c gui\ee_style.c /Foobj\ || exit /b 1
rc /nologo /i gui /fo obj\eagle_ear_gui.res gui\eagle_ear_gui.rc || exit /b 1
link %LF% /SUBSYSTEM:WINDOWS /MANIFEST:NO /OUT:bin\EagleEar-C.exe obj\eagle_ear_gui.obj obj\ee_style.obj obj\eagle_ear_gui.res bin\eagle_ear_core.lib %SYSLIBS% user32.lib gdi32.lib shell32.lib gdiplus.lib dwmapi.lib uxtheme.lib || exit /b 1

rem 7) headless tests for the app logic and the --mic stop key (never open a window)
cl %CF% /c tests\test_gui_logic.c /Foobj\ || exit /b 1
link %LF% /SUBSYSTEM:CONSOLE /OUT:bin\eagle_ear_gui_tests.exe obj\test_gui_logic.obj obj\ee_style.obj kernel32.lib user32.lib || exit /b 1
cl %CF% /c tests\console_harness.c /Foobj\ || exit /b 1
link %LF% /SUBSYSTEM:CONSOLE /OUT:bin\eagle_ear_console_harness.exe obj\console_harness.obj kernel32.lib user32.lib || exit /b 1

if not "%KEEP_OBJ%"=="1" rmdir /s /q obj
echo built bin\EagleEar-C.exe, bin\eagle_ear_c.exe, bin\eagle_ear_tests.exe, bin\ee_numdump.exe, bin\eagle_ear.dll, bin\eagle_ear_abi_test.exe, bin\eagle_ear_gui_tests.exe, bin\eagle_ear_console_harness.exe, bin\eagle_ear_core.lib
