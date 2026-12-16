## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: yes

import csv
from OMSimulator import FMU, Settings

Settings.suppressPath = True

# The result file must hold the whole trajectory when simulate() returns,
# not only after terminate(). With a short stop time the simulation emits
# fewer rows than the result buffer holds (bufferSize=10).

def printResult(filename):
  with open(filename, newline='') as f:
    rows = [row for row in csv.reader(f) if row and not row[0].startswith('sep=')]
  times = [float(row[0]) for row in rows[1:]]
  if times:
    print(f'{filename}: {len(times)} rows, last time {times[-1]:g}', flush=True)
  else:
    print(f'{filename}: no rows', flush=True)

for stopTime in [0.033, 0.01]:
  name = 'Gain_%s' % str(stopTime).replace('.', '_')
  fmu = FMU('../resources/Modelica.Blocks.Math.Gain.fmu', instanceName=name)
  fmu.instantiate()
  fmu.setStopTime(stopTime)
  fmu.setResultFile(f'{name}_res.csv')
  fmu.initialize()
  fmu.simulate()
  printResult(f'{name}_res.csv')
  fmu.terminate()
  printResult(f'{name}_res.csv')
  fmu.delete()

fmu = FMU('../resources/Modelica.Blocks.Math.Gain.fmu', instanceName='Gain_stepUntil')
fmu.instantiate()
fmu.setStopTime(0.033)
fmu.setResultFile('Gain_stepUntil_res.csv')
fmu.initialize()
for time in [0.01, 0.033]:
  fmu.stepUntil(time)
  printResult('Gain_stepUntil_res.csv')
fmu.terminate()
printResult('Gain_stepUntil_res.csv')
fmu.delete()

## Result:
## info:    Result file: Gain_0_033_res.csv (bufferSize=10)
## Gain_0_033_res.csv: 18 rows, last time 0.033
## Gain_0_033_res.csv: 18 rows, last time 0.033
## info:    Result file: Gain_0_01_res.csv (bufferSize=10)
## Gain_0_01_res.csv: 6 rows, last time 0.01
## Gain_0_01_res.csv: 6 rows, last time 0.01
## info:    Result file: Gain_stepUntil_res.csv (bufferSize=10)
## Gain_stepUntil_res.csv: 6 rows, last time 0.01
## Gain_stepUntil_res.csv: 18 rows, last time 0.033
## Gain_stepUntil_res.csv: 18 rows, last time 0.033
## endResult
