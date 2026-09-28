@echo off
setlocal EnableExtensions
call "%~dp0build_qt5_hook.bat"
if errorlevel 1 exit /b 1
if defined NUKE_PYTHON (
    "%NUKE_PYTHON%" "%~dp0tools\build_qt5_catalog.py"
) else (
    where python >nul 2>&1
    if not errorlevel 1 (
        python "%~dp0tools\build_qt5_catalog.py"
    ) else (
        py -3 "%~dp0tools\build_qt5_catalog.py"
    )
)
exit /b %errorlevel%
