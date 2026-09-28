@echo off
setlocal EnableExtensions
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
for %%I in ("%~dp0..\..") do set "ROOT=%%~fI"
if not exist "%ROOT%\build\tests" mkdir "%ROOT%\build\tests"
call :run 5.15.2 5
if errorlevel 1 exit /b 1
call :run 6.5.3 6
exit /b %errorlevel%

:run
set "QT=%ROOT%\..\_ThirdParty\Qt\%~1\msvc2019_64"
set "MAJOR=%~2"
cl /nologo /O2 /MD /W4 /WX /wd4127 /EHsc /std:c++17 /Zc:__cplusplus /permissive- /utf-8 /I"%QT%\include" "%ROOT%\source\tests\font_metrics_bridge_abi.cpp" /Fo"%ROOT%\build\tests\font_metrics_bridge_abi_%MAJOR%.obj" /Fe:"%ROOT%\build\tests\font_metrics_bridge_abi_%MAJOR%.exe" /link "%QT%\lib\Qt%MAJOR%Core.lib" "%QT%\lib\Qt%MAJOR%Gui.lib" user32.lib
if errorlevel 1 exit /b 1
set "PATH=%QT%\bin;%PATH%"
set "QT_QPA_PLATFORM=offscreen"
set "QT_QPA_PLATFORM_PLUGIN_PATH=%QT%\plugins\platforms"
"%ROOT%\build\tests\font_metrics_bridge_abi_%MAJOR%.exe"
exit /b %errorlevel%
