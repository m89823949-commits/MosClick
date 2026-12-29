@echo off
setlocal
cd /d "%~dp0"
if not exist build mkdir build

if not exist build\WebView2Loader.dll copy /y third_party\webview2\WebView2Loader.dll build\WebView2Loader.dll >nul

rem app.rc embeds the MosClick icon (assets\mosclick.ico) and logo (assets\logo.png)
windres -O coff app.rc -o build\app.res -I .
if errorlevel 1 goto fail

g++ -std=c++20 -O2 -municode -mwindows -DNOMINMAX -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -I src  ^
  -o build\MosClick.exe ^
  src\ui\app.cpp src\ui\paint.cpp src\ui\gfx.cpp src\ui\capture.cpp src\ui\main.cpp ^
  src\ui\webauth.cpp src\ui\onboarding.cpp src\ui\layout_text.cpp ^
  src\core\strutil.cpp src\core\json.cpp src\core\http.cpp src\core\latex.cpp ^
  src\core\plaintext.cpp src\core\deepseek.cpp src\core\markdown.cpp ^
  src\core\stt.cpp src\core\recorder.cpp ^
  src\core\fsutil.cpp src\core\secrets.cpp src\core\updater.cpp src\core\autostart.cpp ^
  build\app.res ^
  -lgdiplus -lwinhttp -lbcrypt -lcrypt32 -lole32 -luuid -lshell32 -lgdi32 -lwinmm -ldwmapi ^
  -static -static-libgcc -static-libstdc++
if errorlevel 1 goto fail


echo OK: build\MosClick.exe
exit /b 0

:fail
echo BUILD FAILED
exit /b 1
