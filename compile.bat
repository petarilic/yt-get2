@echo off

echo ========================================
echo YouTube Playlist Downloader 2 - Build
echo ========================================
echo.

:: Get timestamp using PowerShell
for /f "delims=" %%a in ('powershell -Command "Get-Date -Format 'yyyyMMdd_HHmmss'"') do set "timestamp=%%a"

:: Get username and computer name
for /f "delims=" %%a in ('echo %USERNAME%') do set "username=%%a"
for /f "delims=" %%a in ('hostname') do set "hostname=%%a"

:: Log to compile_log.txt
echo. >> compile_log.txt
echo [%timestamp%] - Compilation log >> compile_log.txt
echo. >> compile_log.txt
echo Date/Time: %timestamp% >> compile_log.txt
echo User: %username% >> compile_log.txt
echo Computer: %hostname% >> compile_log.txt
echo. >> compile_log.txt
echo Compiler: GCC (MinGW-w64) >> compile_log.txt

:: Get GCC version
for /f "delims=" %%a in ('gcc --version ^| findstr /C:"gcc version"' ) do echo %%a >> compile_log.txt
echo. >> compile_log.txt

echo Source file: main2.c >> compile_log.txt
echo Resource file: resources.rc >> compile_log.txt
echo Output file: yt-get2.exe >> compile_log.txt
echo. >> compile_log.txt

echo --- Compilation Output --- >> compile_log.txt

echo ========================================
echo YouTube Playlist Downloader 2 - Build
echo ========================================
echo.
echo Source:   main2.c
echo Resource: resources.rc
echo Output:   yt-get2.exe
echo Flags:    -std=c99 -mwindows
echo Libraries: comctl32, gdi32, user32, shell32, ole32, lm
echo.

echo ========================================
echo Step 1: Compiling resources...
echo ========================================

windres resources.rc -O coff -o resources.res 2>>compile_log.txt
if errorlevel 1 goto windres_fail
echo [OK] Resources compiled successfully
goto windres_ok

:windres_fail
echo ========================================
echo [ERROR] Resource compilation failed!
echo ========================================
echo Error code: %errorlevel%
echo.
pause
exit /b 1

:windres_ok

echo ========================================
echo Step 2: Compiling main.c...
echo ========================================

gcc -o yt-get2.exe main2.c resources.res -std=c99 -lcomctl32 -lgdi32 -luser32 -lshell32 -lole32 -lm -mwindows 2>>compile_log.txt
if errorlevel 1 goto gcc_fail

if exist resources.res del resources.res
echo [OK] Main compilation successful
goto gcc_ok

:gcc_fail
if exist resources.res del resources.res
echo ========================================
echo [ERROR] Main compilation failed!
echo ========================================
echo Error code: %errorlevel%
echo.
echo Check compile_log.txt for details.
echo.
pause
exit /b 1

:gcc_ok

echo Status: SUCCESS >> compile_log.txt
for %%A in (yt-get2.exe) do set exe_size=%%~zA
echo Output file size: %exe_size% bytes >> compile_log.txt
dir /b yt-get2.exe >> compile_log.txt 2>&1
echo. >> compile_log.txt
echo Compilation completed without errors >> compile_log.txt

echo ========================================
echo [OK] Build successful!
echo ========================================
echo.
echo Output:   yt-get2.exe (%exe_size% bytes)
echo.
echo Usage:    yt-get2.exe           - GUI mode
echo          yt-get2.exe -u "URL" -f mp3  - CLI mode
echo.
echo Note: yt-dlp.exe and ffmpeg.exe must be in PATH
echo.
pause