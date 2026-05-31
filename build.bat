@echo off
setlocal

where cl >nul 2>nul
if %ERRORLEVEL%==0 (
    if not exist build mkdir build
    cl /nologo /W4 /DUNICODE /D_UNICODE /Fe:build\serial_tool.exe src\main.c user32.lib gdi32.lib
    exit /b %ERRORLEVEL%
)

where gcc >nul 2>nul
if %ERRORLEVEL%==0 (
    if not exist build mkdir build
    gcc -Wall -Wextra -municode -mwindows -o build\serial_tool.exe src\main.c -lgdi32 -luser32
    exit /b %ERRORLEVEL%
)

echo No C compiler found. Install Visual Studio Build Tools or MinGW-w64, then run build.bat again.
exit /b 1
