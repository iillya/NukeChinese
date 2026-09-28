@echo off
setlocal
for %%I in ("%~dp0..\..") do set "ROOT=%%~fI"
set "QT=%ROOT%\..\_ThirdParty\Qt\6.5.3\msvc2019_64"
if not exist "%ROOT%\build\tests" mkdir "%ROOT%\build\tests"
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
cl /nologo /O2 /MD /W4 /WX /LD /EHsc /std:c++17 /Zc:__cplusplus /permissive- /utf-8 /I"%QT%\include" "%~dp0metrics_client.cpp" /Fo"%ROOT%\build\tests\metrics_client.obj" /Fe:"%ROOT%\build\tests\metrics_client.dll" /link /IMPLIB:"%ROOT%\build\tests\metrics_client.lib" "%QT%\lib\Qt6Core.lib" "%QT%\lib\Qt6Gui.lib"
if errorlevel 1 exit /b 1
link /nologo /DLL /OUT:"%ROOT%\build\tests\metrics_output.dll" /IMPLIB:"%ROOT%\build\tests\metrics_output.lib" "%ROOT%\build\tests\metrics_client.obj" "%QT%\lib\Qt6Core.lib" "%QT%\lib\Qt6Gui.lib"
if errorlevel 1 exit /b 1
cl /nologo /O2 /MD /W4 /WX /EHsc /std:c++17 /Zc:__cplusplus /permissive- /utf-8 /I"%QT%\include" "%~dp0runtime.cpp" /Fo"%ROOT%\build\tests\runtime.obj" /Fe:"%ROOT%\build\tests\runtime.exe" /link "%QT%\lib\Qt6Core.lib" "%QT%\lib\Qt6Gui.lib" "%QT%\lib\Qt6Widgets.lib" "%QT%\lib\Qt6Qml.lib" "%QT%\lib\Qt6Quick.lib" "%QT%\lib\Qt6QuickWidgets.lib" user32.lib shell32.lib version.lib
if errorlevel 1 exit /b 1
set "PATH=%QT%\bin;%PATH%"
set "QT_QPA_PLATFORM=offscreen"
set "QT_QPA_PLATFORM_PLUGIN_PATH=%QT%\plugins\platforms"
set "QML_IMPORT_PATH=%QT%\qml"
"%ROOT%\build\tests\runtime.exe" "%ROOT%\build\out"
if errorlevel 1 exit /b 1
set "HOST=C:\Program Files\Nuke17.1v2"
set "PATH=%HOST%;%PATH%"
set "QT_QPA_PLATFORM=windows"
set "QT_QPA_PLATFORM_PLUGIN_PATH=%HOST%\qtplugins\platforms"
"%ROOT%\build\tests\runtime.exe" "%ROOT%\build\out"
exit /b %ERRORLEVEL%
