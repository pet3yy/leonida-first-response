# Configure + build the plugin with the VS Build Tools' bundled CMake (no PATH setup needed).
$cm = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if (-not (Test-Path $cm)) { $cm = "cmake" }
$p = "$PSScriptRoot\..\plugin"
& $cm -S $p -B "$p\build" -G "Visual Studio 17 2022" -A x64; if ($LASTEXITCODE) { exit $LASTEXITCODE }
& $cm --build "$p\build" --config Release
