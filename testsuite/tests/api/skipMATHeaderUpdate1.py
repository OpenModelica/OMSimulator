## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: no
## the FMUs this test loads leak memory inside their own binaries

## With --skipMATHeaderUpdate the header of a .mat file has 0 points until the
## file is closed. The unfinished file can be read, and the final file is the same.

import shutil
import struct
from pathlib import Path

from OMSimulator import FMU, Capi, Settings

Settings.suppressPath = True

def points(filename):
  data = Path(filename).read_bytes()
  header = data.index(b'data_2\0') - 20
  return struct.unpack_from('i', data, header + 8)[0]

for name in ('default', 'skip'):
  if name == 'skip':
    Capi.setCommandLineOption('--skipMATHeaderUpdate=true')
  fmu = FMU('../resources/Modelica.Blocks.Math.Gain.fmu')
  fmu.mode = 'me'
  fmu.stopTime = 1.0
  fmu.instantiate()
  fmu.setResultFile(f'{name}.mat')
  fmu.initialize()
  fmu.stepUntil(1.0)
  shutil.copy(f'{name}.mat', f'{name}_unfinished.mat')
  fmu.terminate()
  fmu.delete()
  print(f'{name}: {points(f"{name}_unfinished.mat")} points, then {points(f"{name}.mat")}', flush=True)

print('same file:', Path('default.mat').read_bytes() == Path('skip.mat').read_bytes(), flush=True)
print('unfinished file:', Capi.compareSimulationResults('skip_unfinished.mat', 'default.mat', 'Gain.y', 'Gain.y', 1e-9, 1e-9), flush=True)

## Result:
## info:    model doesn't contain any continuous state
## info:    maximum step size for 'Gain.root': 0.002000
## info:    Result file: default.mat (bufferSize=10)
## info:    Final Statistics for 'Gain.root':
##          NumSteps = 501 NumRhsEvals  = 502 NumLinSolvSetups = 26
##          NumNonlinSolvIters = 501 NumNonlinSolvConvFails = 0 NumErrTestFails = 0
## default: 501 points, then 501
## info:    model doesn't contain any continuous state
## info:    maximum step size for 'Gain.root': 0.002000
## info:    Result file: skip.mat (bufferSize=10)
## info:    Final Statistics for 'Gain.root':
##          NumSteps = 501 NumRhsEvals  = 502 NumLinSolvSetups = 26
##          NumNonlinSolvIters = 501 NumNonlinSolvConvFails = 0 NumErrTestFails = 0
## skip: 0 points, then 501
## same file: True
## unfinished file: 1
## endResult
