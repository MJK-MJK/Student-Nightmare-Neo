@echo off
chcp 65001 >nul
setlocal enabledelayedexpansion
cd /d "%~dp0"
set "ROOT=%~dp0.."

echo.
echo [1/8] Reading version.json...
set "VERSION="
for /f "delims=" %%v in ('python gen_version.py') do set "VERSION=%%v"
if not defined VERSION goto fail
echo Version: !VERSION!

echo [2/8] Preparing icon and compiling uninstaller resources...
if exist payload rmdir /s /q payload
mkdir payload
if errorlevel 1 goto fail
copy /y "%ROOT%\resources\app.ico" "payload\app.ico" >nul || goto fail
windres -O coff -i uninstaller.rc -o uninstaller.o
if errorlevel 1 goto fail

echo [3/8] Building static uninstaller...
g++ -std=c++17 -O2 -mwindows -static -static-libgcc -static-libstdc++ uninstaller.cpp uninstaller.o -o payload\uninstall.exe -lshell32 -ladvapi32
if errorlevel 1 goto fail

echo [4/8] Building full Electron LZX-compressed payload...
python make_payload.py
if errorlevel 1 goto fail

echo [5/8] Compiling installer resources...
windres -O coff -i installer.rc -o installer.o
if errorlevel 1 goto fail
if exist payload.cab del /q payload.cab
if exist payload_stream.bin del /q payload_stream.bin

echo [6/8] Building static installer...
g++ -std=c++17 -O2 -mwindows -static -static-libgcc -static-libstdc++ installer.cpp installer.o -o "Student-Nightmare-Neo_installer_!VERSION!.exe" -lshell32 -ladvapi32 -lole32 -luuid -lcomctl32 -luxtheme
if errorlevel 1 goto fail
if exist "安装程序.exe" del /q "安装程序.exe"

echo [7/8] Verifying static linking and runtime DLL closure...
python check_deps.py "Student-Nightmare-Neo_installer_!VERSION!.exe" payload\uninstall.exe --manifest payload_manifest.json
if errorlevel 1 goto fail

echo [8/8] Cleaning temporary build files...
if exist installer.o del /q installer.o
if exist uninstaller.o del /q uninstaller.o
if exist payload rmdir /s /q payload
if exist payload.cab del /q payload.cab
if exist payload_stream.bin del /q payload_stream.bin
if exist payload_manifest.json del /q payload_manifest.json

echo.
echo Build succeeded: %~dp0Student-Nightmare-Neo_installer_!VERSION!.exe
echo.
endlocal
exit /b 0

:fail
echo.
echo BUILD FAILED.
if exist payload rmdir /s /q payload
if exist payload.cab del /q payload.cab
if exist payload_stream.bin del /q payload_stream.bin
if exist payload_manifest.json del /q payload_manifest.json
endlocal
exit /b 1
