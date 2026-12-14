@echo off
REM Run as Administrator (needed to write to Common Files\VST3)
cmake -B build || goto :err
cmake --build build --config Release || goto :err

set SRC=build\TubeAmp_artefacts\Release\VST3\Tube Amp.vst3
set DST=%CommonProgramFiles%\VST3\Tube Amp.vst3
xcopy "%SRC%" "%DST%\" /E /I /Y || goto :err

echo.
echo Done. In REAPER: Options - Preferences - Plug-ins - VST - Re-scan.
pause
exit /b 0
:err
echo BUILD OR INSTALL FAILED
pause
exit /b 1
