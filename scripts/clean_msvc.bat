@echo off
cd /d "%~dp0.."
if errorlevel 1 exit /b %errorlevel%
call "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat"
if errorlevel 1 exit /b %errorlevel%
nmake /f Makefile clean
exit /b %errorlevel%
