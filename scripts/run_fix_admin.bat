@echo off
cd /d "%~dp0.."
if errorlevel 1 (
    echo Failed to change to the project directory.
    pause
    exit /b %errorlevel%
)

echo Running RUAWDS with administrator privileges...
echo.
build\ruawds.exe fix
echo.
echo Command finished with exit code %errorlevel%.
pause
exit /b %errorlevel%
