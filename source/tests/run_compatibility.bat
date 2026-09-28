@echo off
setlocal
for %%I in ("%~dp0..\..") do set "ROOT=%%~fI"
if not exist "%ROOT%\build\tests" mkdir "%ROOT%\build\tests"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
for %%R in (0 1) do (
    rc /nologo /dBUILD_REVISION=%%R /fo "%ROOT%\build\tests\version-%%R.res" "%~dp0qt_version_fixture.rc"
    if errorlevel 1 exit /b 1
    link /nologo /DLL /NOENTRY /MACHINE:X64 /OUT:"%ROOT%\build\tests\version-%%R.dll" "%ROOT%\build\tests\version-%%R.res"
    if errorlevel 1 exit /b 1
)
cl /nologo /O2 /MT /W4 /WX /EHsc /std:c++17 /utf-8 "%~dp0compatibility.cpp" /Fo"%ROOT%\build\tests\compatibility.obj" /Fe:"%ROOT%\build\tests\compatibility.exe" /link /SUBSYSTEM:CONSOLE version.lib user32.lib shell32.lib
if errorlevel 1 exit /b 1
"%ROOT%\build\tests\compatibility.exe" "%ROOT%\build\out\NukeChineseHook.dll" "C:\Program Files\Nuke17.1v2" "%ROOT%\build\tests\version-0.dll" "%ROOT%\build\tests\version-1.dll" "%ROOT%\..\_ThirdParty\Qt\5.6.1\msvc2015_64\bin" "%ROOT%\..\_ThirdParty\Qt\5.12.5\msvc2017_64\bin" "%ROOT%\..\_ThirdParty\Qt\5.15.2\mingw81_64\bin" "%ROOT%\build\tests\host-map" "%ROOT%\..\_ThirdParty\Qt\6.8.3\msvc2022_64\bin" "%ROOT%\build\compat\qt5.15.2\NukeChineseHook.dll" "%ROOT%\..\_ThirdParty\Qt\5.15.2\msvc2019_64\bin"
exit /b %ERRORLEVEL%
