@echo off
setlocal EnableExtensions

rem Build the Qt 5 hook separately. The installer keeps it in qt5\ alongside
rem its matching official Qt 5 catalog.
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
set "QT=%ROOT%\..\_ThirdParty\Qt\5.15.2\msvc2019_64"
set "OUT=%ROOT%\build\compat\qt5.15.2"
set "OBJ=%ROOT%\build\obj\qt5.15.2"
if not exist "%QT%\lib\Qt5QuickWidgets.lib" (
    echo Qt 5.15.2 MSVC x64 SDK was not found.
    exit /b 1
)
if not exist "%OUT%" mkdir "%OUT%"
if not exist "%OUT%\translations" mkdir "%OUT%\translations"
if not exist "%OBJ%" mkdir "%OBJ%"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1

rem Qt 5 headers emit C4127 under MSVC 2022; keep all other W4 warnings fatal.
rc /nologo /I"%ROOT%\icon" /fo "%OBJ%\app_icon.res" "%ROOT%\icon\app_icon.rc"
if errorlevel 1 exit /b 1
cl /nologo /O2 /MD /W4 /WX /wd4127 /LD /EHsc /std:c++17 /Zc:__cplusplus /permissive- /utf-8 /I"%QT%\include" "%ROOT%\source\hook.cpp" /Fo"%OBJ%\hook.obj" /Fe:"%OUT%\NukeChineseHook.dll" /link /IMPLIB:"%OBJ%\hook.lib" "%OBJ%\app_icon.res" "%QT%\lib\Qt5Core.lib" "%QT%\lib\Qt5Gui.lib" "%QT%\lib\Qt5Widgets.lib" "%QT%\lib\Qt5Qml.lib" "%QT%\lib\Qt5Quick.lib" "%QT%\lib\Qt5QuickWidgets.lib" user32.lib shell32.lib version.lib
if errorlevel 1 exit /b 1

copy /Y "%QT%\translations\qt_zh_CN.qm" "%OUT%\translations\qt_official_zh_CN.qm" >nul
if errorlevel 1 exit /b 1

cl /nologo /O2 /MT /W4 /WX /EHsc /std:c++17 /utf-8 "%ROOT%\source\tests\qt5_runtime_floor.cpp" /Fo"%OBJ%\runtime_floor.obj" /Fe:"%OBJ%\runtime_floor.exe" /link version.lib user32.lib shell32.lib
if errorlevel 1 exit /b 1
"%OBJ%\runtime_floor.exe" "%OUT%\NukeChineseHook.dll" "%QT%\bin"
if errorlevel 1 exit /b 1

cl /nologo /O2 /MD /W4 /WX /wd4127 /EHsc /std:c++17 /Zc:__cplusplus /permissive- /utf-8 /I"%QT%\include" "%ROOT%\source\tests\qt5_runtime_smoke.cpp" /Fo"%OBJ%\runtime_smoke.obj" /Fe:"%OBJ%\runtime_smoke.exe" /link "%QT%\lib\Qt5Core.lib" "%QT%\lib\Qt5Gui.lib" "%QT%\lib\Qt5Widgets.lib" "%QT%\lib\Qt5Qml.lib" "%QT%\lib\Qt5Quick.lib" "%QT%\lib\Qt5QuickWidgets.lib" user32.lib shell32.lib version.lib
if errorlevel 1 exit /b 1
set "PATH=%QT%\bin;%PATH%"
set "QT_QPA_PLATFORM=offscreen"
set "QT_QPA_PLATFORM_PLUGIN_PATH=%QT%\plugins\platforms"
set "QML2_IMPORT_PATH=%QT%\qml"
"%OBJ%\runtime_smoke.exe" "%OUT%"
exit /b %ERRORLEVEL%
