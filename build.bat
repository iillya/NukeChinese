@echo off
call "%~dp0source\build.bat" %*
exit /b %errorlevel%
