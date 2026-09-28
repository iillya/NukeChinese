@echo off
setlocal
for %%I in ("%~dp0..\..") do set "ROOT=%%~fI"
if not exist "%ROOT%\build\tests" mkdir "%ROOT%\build\tests"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cl /nologo /O2 /MT /W4 /WX /EHsc /std:c++17 /utf-8 "%~dp0inject_probe.cpp" /Fo"%ROOT%\build\tests\inject_probe.obj" /Fe:"%ROOT%\build\tests\inject_probe.exe" /link /SUBSYSTEM:CONSOLE version.lib user32.lib shell32.lib
exit /b %ERRORLEVEL%
