@echo off
setlocal
for %%I in ("%~dp0..\..") do set "ROOT=%%~fI"
if not exist "%ROOT%\build\tests" mkdir "%ROOT%\build\tests"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
call :test 5.15.2
if errorlevel 1 exit /b 1
call :test 6.5.3
exit /b %ERRORLEVEL%
:test
set "QT=%ROOT%\..\_ThirdParty\Qt\%1\msvc2019_64"
set "MAJOR=%1"
set "MAJOR=%MAJOR:~0,1%"
cl /nologo /O2 /MD /W4 /WX /wd4127 /EHsc /std:c++17 /Zc:__cplusplus /permissive- /utf-8 /I"%QT%\include" "%~dp0viewer_warning_upload.cpp" /Fo"%ROOT%\build\tests\viewer-warning-%1.obj" /Fe:"%ROOT%\build\tests\viewer-warning-%1.exe" /link "%QT%\lib\Qt%MAJOR%Core.lib" "%QT%\lib\Qt%MAJOR%Gui.lib"
if errorlevel 1 exit /b 1
set "PATH=%QT%\bin;%PATH%"
"%ROOT%\build\tests\viewer-warning-%1.exe"
exit /b %ERRORLEVEL%
