## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: no
## the FMUs this test loads leak memory inside their own binaries

## --resultFile= runs an FMU without a result file.

import os

from OMSimulator.cli import main

for args in ([], ['--resultFile=']):
  before = set(os.listdir())
  main(['../resources/Modelica.Blocks.Math.Gain.fmu', '--mode=me', '--stopTime=1', *args])
  print(f'{args}: {sorted(set(os.listdir()) - before)}', flush=True)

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
## info:    Result file: Modelica.Blocks.Math.Gain_res.mat (bufferSize=10)
## info:    Final Statistics for 'Gain.root':
##          NumSteps = 501 NumRhsEvals  = 502 NumLinSolvSetups = 26
##          NumNonlinSolvIters = 501 NumNonlinSolvConvFails = 0 NumErrTestFails = 0
## []: ['Modelica.Blocks.Math.Gain_res.mat']
## info: *** FMU Simulation Info ***
##      - model     : Modelica.Blocks.Math.Gain (model exchange)
##      - fmiVersion: 2.0
##      - startTime : 0.000000
##      - stopTime  : 1.000000
##      - tolerance : 1e-06
##      - stepSize  : 0.002
## info:    model doesn't contain any continuous state
## info:    maximum step size for 'Gain.root': 0.002000
## info:    No result file will be created
## info:    Final Statistics for 'Gain.root':
##          NumSteps = 501 NumRhsEvals  = 502 NumLinSolvSetups = 26
##          NumNonlinSolvIters = 501 NumNonlinSolvConvFails = 0 NumErrTestFails = 0
## ['--resultFile=']: []
## endResult
