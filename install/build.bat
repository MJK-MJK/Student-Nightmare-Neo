@echo off
chcp 65001 >nul
setlocal enabledelayedexpansion
cd /d "%~dp0"
set "ROOT=%~dp0.."

echo.
echo [1/7] Reading version.json...
set "VERSION="
for /f "delims=" %%v in ('python gen_version.py') do set "VERSION=%%v"
if not defined VERSION goto fail
echo Version: !VERSION!

echo [2/7] Preparing payload from project root...
if exist payload rmdir /s /q payload
mkdir payload\ui
if errorlevel 1 goto fail
copy /y "%ROOT%\Student-Nightmare-Neo.exe" "payload\" >nul || goto fail
copy /y "%ROOT%\WebView2Loader.dll" "payload\" >nul || goto fail
copy /y "%ROOT%\libgcc_s_seh-1.dll" "payload\" >nul || goto fail
copy /y "%ROOT%\libstdc++-6.dll" "payload\" >nul || goto fail
copy /y "%ROOT%\libwinpthread-1.dll" "payload\" >nul || goto fail
copy /y "%ROOT%\README.md" "payload\" >nul || goto fail
copy /y "%ROOT%\LICENSE.txt" "payload\" >nul || goto fail
copy /y "%ROOT%\resources\app.ico" "payload\" >nul || goto fail
copy /y "%ROOT%\resources\Help.md" "payload\" >nul || goto fail
copy /y "%ROOT%\resources\HomeWork.docx" "payload\" >nul || goto fail
copy /y "%ROOT%\resources\HomeWork.txt" "payload\" >nul || goto fail
copy /y "%ROOT%\resources\Thanks.mp4" "payload\" >nul || goto fail
copy /y "%ROOT%\ui\index.html" "payload\ui\" >nul || goto fail
copy /y "%ROOT%\ui\style.css" "payload\ui\" >nul || goto fail
copy /y "%ROOT%\ui\app.js" "payload\ui\" >nul || goto fail

echo [3/7] Compiling uninstaller resources...
windres -O coff -i uninstaller.rc -o uninstaller.o
if errorlevel 1 goto fail

echo [4/7] Building uninstaller...
g++ -std=c++17 -O2 -mwindows -static -static-libgcc -static-libstdc++ uninstaller.cpp uninstaller.o -o payload\uninstaller.exe -lshell32 -ladvapi32
if errorlevel 1 goto fail

echo [5/7] Building installer...
windres -O coff -i installer.rc -o installer.o
if errorlevel 1 goto fail
set "OUTPUT=Student-Nightmare-Neo_installer_!VERSION!.exe"
g++ -std=c++17 -O2 -mwindows -static -static-libgcc -static-libstdc++ installer.cpp installer.o -o "!OUTPUT!" -lshell32 -ladvapi32 -lole32 -luuid -lcomctl32 -luxtheme
if errorlevel 1 goto fail
if exist "安装程序.exe" del /q "安装程序.exe"

echo [6/7] Verifying DLL dependencies (installer + payload closure)...
python check_deps.py "!OUTPUT!" payload\uninstaller.exe payload
if errorlevel 1 goto fail

echo [7/7] Cleaning temporary build files...
if exist installer.o del /q installer.o
if exist uninstaller.o del /q uninstaller.o
if exist payload rmdir /s /q payload

echo.
echo Build succeeded: %~dp0!OUTPUT!
echo.
endlocal
exit /b 0

:fail
echo.
echo BUILD FAILED.
if exist payload rmdir /s /q payload
endlocal
exit /b 1
