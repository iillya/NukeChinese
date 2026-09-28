@echo off
setlocal EnableExtensions
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
set "QT=%ROOT%\..\_ThirdParty\Qt\6.5.3\msvc2019_64"
set "OUT=%ROOT%\build\out"
set "OBJ=%ROOT%\build\obj"
set "DEFINES="
if /I "%~1"=="--probe" (
    set "DEFINES=/DNUKE_LOCALIZER_PROBE_BUILD"
    set "OUT=%ROOT%\build\diagnostic"
    set "OBJ=%ROOT%\build\obj\diagnostic"
)
if not exist "%QT%\lib\Qt6Widgets.lib" exit /b 1
if not exist "%OUT%\translations" mkdir "%OUT%\translations"
if not exist "%OBJ%" mkdir "%OBJ%"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
rc /nologo /I"%ROOT%\icon" /fo "%OBJ%\app_icon.res" "%ROOT%\icon\app_icon.rc"
if errorlevel 1 exit /b 1
cl /nologo /O2 /MD /W4 /WX /LD /EHsc /std:c++17 /Zc:__cplusplus /permissive- /utf-8 %DEFINES% /I"%QT%\include" "%~dp0hook.cpp" /Fo"%OBJ%\hook.obj" /Fe:"%OUT%\NukeChineseHook.dll" /link /IMPLIB:"%OBJ%\hook.lib" "%OBJ%\app_icon.res" "%QT%\lib\Qt6Core.lib" "%QT%\lib\Qt6Gui.lib" "%QT%\lib\Qt6Widgets.lib" "%QT%\lib\Qt6Qml.lib" "%QT%\lib\Qt6Quick.lib" "%QT%\lib\Qt6QuickWidgets.lib" user32.lib shell32.lib version.lib
if errorlevel 1 exit /b 1
cl /nologo /O2 /MT /W4 /WX /EHsc /std:c++17 /utf-8 "%~dp0launcher.cpp" "%OBJ%\app_icon.res" /Fo"%OBJ%\launcher.obj" /Fe:"%OUT%\NukeChineseLauncher.exe" /link /SUBSYSTEM:WINDOWS user32.lib shell32.lib version.lib
if errorlevel 1 exit /b 1
cl /nologo /O2 /MT /W4 /WX /EHsc /std:c++17 /utf-8 /DNUKE_CHINESE_NUKEX "%~dp0launcher.cpp" "%OBJ%\app_icon.res" /Fo"%OBJ%\launcher-nukex.obj" /Fe:"%OUT%\NukeXChineseLauncher.exe" /link /SUBSYSTEM:WINDOWS user32.lib shell32.lib version.lib
if errorlevel 1 exit /b 1
cl /nologo /O2 /MT /W4 /WX /EHsc /std:c++17 /utf-8 /DNUKE_CHINESE_STUDIO "%~dp0launcher.cpp" "%OBJ%\app_icon.res" /Fo"%OBJ%\launcher-studio.obj" /Fe:"%OUT%\NukeStudioChineseLauncher.exe" /link /SUBSYSTEM:WINDOWS user32.lib shell32.lib version.lib
if errorlevel 1 exit /b 1
copy /Y "%~dp0translations\dictionary_ui_zh.json" "%OUT%\translations\" >nul
if errorlevel 1 exit /b 1
copy /Y "%~dp0translations\dictionary_qm_zh.json" "%OUT%\translations\" >nul
if errorlevel 1 exit /b 1
copy /Y "%QT%\translations\qtbase_zh_CN.qm" "%OUT%\translations\qt_official_zh_CN.qm" >nul
if errorlevel 1 exit /b 1
if /I "%~1"=="--runtime-only" exit /b 0
if /I "%~1"=="--probe" exit /b 0
call "%~dp0build_qt5_payload.bat"
if errorlevel 1 exit /b 1
call "%~dp0build_inno.bat" --package-only
exit /b %ERRORLEVEL%
