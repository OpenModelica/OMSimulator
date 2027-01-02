## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: no
## the FMUs this test loads leak memory inside their own binaries

## --resultVariables writes only the listed variables to the result file.

from OMSimulator import Capi
from OMSimulator.cli import main

with open('variables.txt', 'w') as f:
  f.write('y\nk\nnotInTheFMU\n')

fmu = '../resources/Modelica.Blocks.Math.Gain.fmu'
for args in ([], ['--resultVariables=variables.txt']):
  main([fmu, '--mode=me', '--stopTime=1', '--resultFile=gain.mat', *args])
  print(f'{args}: {Capi.getResultFileSignals("gain.mat")}', flush=True)

## Result:
## info: *** FMU Simulation Info ***
##      - model     : Modelica.Blocks.Math.Gain (model exchange)
##      - fmiVersion: 2.0
##      - startTime : 0.000000
##      - stopTime  : 1.000000
##      - tolerance : 1e-06
##      - stepSize  : 0.002
## info:    model doesn't contain any continuous state
## info:    maximum step size for 'Gain.root': 0.002000
## info:    Result file: gain.mat (bufferSize=10)
## info:    Final Statistics for 'Gain.root':
##          NumSteps = 501 NumRhsEvals  = 502 NumLinSolvSetups = 26
##          NumNonlinSolvIters = 501 NumNonlinSolvConvFails = 0 NumErrTestFails = 0
## []: ['time,Gain.u,Gain.y,Gain.k', <Status.ok: 0>]
## info: *** FMU Simulation Info ***
##      - model     : Modelica.Blocks.Math.Gain (model exchange)
##      - fmiVersion: 2.0
##      - startTime : 0.000000
##      - stopTime  : 1.000000
##      - tolerance : 1e-06
##      - stepSize  : 0.002
## info: 1 of 3 variables in variables.txt are not in the FMU, e.g. notInTheFMU
## info:    model doesn't contain any continuous state
## info:    maximum step size for 'Gain.root': 0.002000
## info:    Result file: gain.mat (bufferSize=10)
## info:    Final Statistics for 'Gain.root':
##          NumSteps = 501 NumRhsEvals  = 502 NumLinSolvSetups = 26
##          NumNonlinSolvIters = 501 NumNonlinSolvConvFails = 0 NumErrTestFails = 0
## ['--resultVariables=variables.txt']: ['time,Gain.y,Gain.k', <Status.ok: 0>]
## endResult
