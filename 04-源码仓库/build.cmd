@echo off
setlocal EnableExtensions DisableDelayedExpansion
cd /d "%~dp0"
set "FINDER=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%FINDER%" goto :missing
for /f "usebackq delims=" %%V in (`"%FINDER%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%V"
if not defined VSROOT goto :missing
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
if not exist build mkdir build
if not exist release mkdir release
set "FLAGS=/nologo /utf-8 /std:c++17 /EHsc /W4 /WX /O2 /MT /DUNICODE /D_UNICODE /guard:cf"
set "LIBS=user32.lib gdi32.lib shell32.lib advapi32.lib ole32.lib vds_uuid.lib"
rc.exe /nologo /fo build\bootfix.res src\app.rc
if errorlevel 1 exit /b 1
cl.exe %FLAGS% src\tests.cpp /Fobuild\tests.obj /Febuild\tests.exe %LIBS% build\bootfix.res /link /manifest:no /guard:cf
if errorlevel 1 exit /b 1
build\tests.exe
if errorlevel 1 exit /b 1
cl.exe %FLAGS% src\main.cpp /Fobuild\bootfix.obj /Ferelease\BootFix.exe %LIBS% build\bootfix.res /link /subsystem:windows /manifest:no /guard:cf
if errorlevel 1 exit /b 1
echo Ready: release\BootFix.exe
exit /b 0
:missing
echo Install Visual Studio 2022 C++ x64 Build Tools and a Windows SDK.
exit /b 1
