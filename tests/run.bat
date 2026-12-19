@echo off
rem Builds the tests into the folder given as the first argument and runs person_test.
call "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
cl /nologo /std:c++17 /EHsc /W4 /WX /utf-8 "%~dp0person_test.cpp" /Fo"%~1\\" /Fe"%~1\person_test.exe" || exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /DNOMINMAX /I "%~dp0..\plugin\SDK\inc" "%~dp0hud_preview.cpp" /Fo"%~1\\" /Fe"%~1\hud_preview.exe" /link gdiplus.lib ole32.lib user32.lib gdi32.lib || exit /b 1
cl /nologo /std:c++17 /EHsc /utf-8 /DNOMINMAX /I "%~dp0..\plugin\SDK\inc" "%~dp0radio_test.cpp" /Fo"%~1\\" /Fe"%~1\radio_test.exe" || exit /b 1
cl /nologo /std:c++17 /EHsc /W4 /WX /utf-8 /DNOMINMAX /I "%~dp0..\plugin\SDK\inc" /I "%~dp0..\plugin\SDK" "%~dp0host_test.cpp" /Fo"%~1\\" /Fe"%~1\host_test.exe" || exit /b 1
"%~1\host_test.exe" || exit /b 1
"%~1\hud_preview.exe" 1920 1080 check - || exit /b 1
"%~1\radio_test.exe" || exit /b 1
"%~1\person_test.exe"
