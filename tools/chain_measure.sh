#!/bin/bash
# waits for the v1-6 measurement (last match: vs v4-9), then measures v1-7 and v1-8 the same way
cd "$(dirname "$0")/.."
until [ -f games/meas_Kijin_v1-6_vs_v4-9_150/summary.json ]; do sleep 30; done
cmd //c "tools\measure_vs_homei.bat release\Kijin_v1-7.exe 100 150" > reports/meas_v1-7_150.log 2>&1
cmd //c "tools\measure_vs_homei.bat release\Kijin_v1-8.exe 100 150" > reports/meas_v1-8_150.log 2>&1
