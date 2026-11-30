@echo off
rem Strength check of one Kijin exe against Homei v4-6_nnue, v4-5, v4-9 (150 ms, 4 threads, Hash 256, 1 game at a time).
rem Usage: tools\measure_vs_homei.bat release\Kijin_v1-6.exe [games] [tc]
setlocal
set EXE=%1
set GAMES=%2
if "%GAMES%"=="" set GAMES=100
set TC=%3
if "%TC%"=="" set TC=150
for %%N in (%EXE%) do set TAG=%%~nN
py -3.12 -I tools\match.py --a %EXE% --b opponents\Homei_v4-6_nnue.exe --b-nnue opponents\homei_v46_gen1.nn --tc %TC% --games %GAMES% --threads 4 --hash 256 --concurrency 1 --openings data\openings\ladder.txt --stop-los 0.03 --name meas_%TAG%_vs_v4-6_%TC%
py -3.12 -I tools\match.py --a %EXE% --b opponents\Homei_v4-5.exe --tc %TC% --games %GAMES% --threads 4 --hash 256 --concurrency 1 --openings data\openings\ladder.txt --stop-los 0.03 --name meas_%TAG%_vs_v4-5_%TC%
py -3.12 -I tools\match.py --a %EXE% --b opponents\Homei_v4-9.exe --tc %TC% --games %GAMES% --threads 4 --hash 256 --concurrency 1 --openings data\openings\ladder.txt --stop-los 0.03 --name meas_%TAG%_vs_v4-9_%TC%
