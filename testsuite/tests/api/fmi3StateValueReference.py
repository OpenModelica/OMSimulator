## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: yes
## macos-x86_64: yes
## asan: no
## the FMUs this test loads leak memory inside their own binaries

## FMI 3.0 refers to the state of a derivative by its value reference, not by
## an index. Dahlquist3 is changed so that its state x (valueReference 1) is
## an initial unknown; if x is not found as a state, OMSimulator warns that x
## is wrongly listed.

import re
import zipfile

from OMSimulator import FMU, Settings

Settings.suppressPath = True

def makeFMU(src, dst, replacements):
  with zipfile.ZipFile(src) as zin, zipfile.ZipFile(dst, 'w', zipfile.ZIP_DEFLATED) as zout:
    for item in zin.infolist():
      data = zin.read(item.filename)
      if item.filename == 'modelDescription.xml':
        data = data.decode()
        for pattern, replacement in replacements:
          data, n = re.subn(pattern, replacement, data)
          assert n == 1
        data = data.encode()
      zout.writestr(item, data)

def run(path, mode):
  print(f'{path} ({mode})', flush=True)
  fmu = FMU(path)
  fmu.mode = mode
  fmu.instanceName = path.removesuffix('.fmu') + '_' + mode
  try:
    fmu.instantiate()
    fmu.setResultFile('')
    fmu.setStopTime(1.0)
    fmu.initialize()
    fmu.simulate()
    print(f'x = {fmu.getValue("x"):.4f}', flush=True)
    fmu.terminate()
    fmu.delete()
  except Exception as e:
    print(f'Error: {e}', flush=True)

dahlquist = '../resources/Dahlquist3.fmu'
makeFMU(dahlquist, 'StateApprox.fmu', [
  (r'(name="x"[^>]*)initial="exact"', r'\1initial="approx"'),
  (r'(<InitialUnknown valueReference="2")', r'<InitialUnknown valueReference="1"/>\n    \1')])

run('StateApprox.fmu', 'cs')
run('StateApprox.fmu', 'me')

## Result:
## StateApprox.fmu (cs)
## info:    No result file will be created
## x = 0.3487
## StateApprox.fmu (me)
## info:    maximum step size for 'StateApprox_me.root': 0.100000
## info:    No result file will be created
## x = 0.3679
## info:    Final Statistics for 'StateApprox_me.root':
##          NumSteps = 41 NumRhsEvals  = 61 NumLinSolvSetups = 28
##          NumNonlinSolvIters = 60 NumNonlinSolvConvFails = 0 NumErrTestFails = 3
## endResult
