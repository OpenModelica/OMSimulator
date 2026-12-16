## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: yes
## macos-x86_64: yes
## asan: no
## the FMUs this test loads leak memory inside their own binaries

## FMI 3.0 lists dependencies and unknowns in <ModelStructure> by value
## reference. VanDerPol3 is changed so that x1 is an input and dx1 = der(x1)
## an output with a direct feedthrough from x1. Two copies are connected in an
## algebraic loop, for which KINSOL uses directional derivatives only if all
## FMUs in the loop provide them:
##   x1 = mu*(1 - x0^2)*x1 - x0 = -3*x1 - 2  ->  x1 = -0.5

import re
import zipfile

from OMSimulator import SSP, CRef, Settings

Settings.suppressPath = True

def makeFMU(src, dst, replacements):
  with zipfile.ZipFile(src) as zin, zipfile.ZipFile(dst, 'w', zipfile.ZIP_DEFLATED) as zout:
    for item in zin.infolist():
      data = zin.read(item.filename)
      if item.filename == 'modelDescription.xml':
        data = data.decode()
        for pattern, replacement in replacements:
          data, n = re.subn(pattern, replacement, data)
          assert n == 1, pattern
        data = data.encode()
      zout.writestr(item, data)

makeFMU('../resources/VanDerPol3.fmu', 'VanDerPolLoop3.fmu', [
  (r'name="der\(x0\)"(.*) derivative="1"', r'name="dx0"\1'),
  (r'name="x1"(.*)causality="output" variability="continuous" initial="exact"', r'name="x1"\1causality="input" variability="continuous"'),
  (r'name="der\(x1\)" valueReference="4" causality="local"(.*) derivative="3"', r'name="dx1" valueReference="4" causality="output"\1'),
  (r'<Output valueReference="3" dependencies=""/>', r'<Output valueReference="4" dependencies="3"/>'),
  (r'\s*<ContinuousStateDerivative valueReference="2"[^>]*/>', ''),
  (r'\s*<ContinuousStateDerivative valueReference="4"[^>]*/>', ''),
  (r'\s*<InitialUnknown valueReference="2"[^>]*/>', ''),
  (r'<InitialUnknown valueReference="4" dependencies="1 3 5" dependenciesKind="dependent dependent dependent"/>', r'<InitialUnknown valueReference="4" dependencies="3"/>')])

model = SSP()
model.addResource('VanDerPolLoop3.fmu', new_name='resources/VanDerPolLoop3.fmu')
model.addComponent(CRef('default', 'A'), 'resources/VanDerPolLoop3.fmu')
model.addComponent(CRef('default', 'B'), 'resources/VanDerPolLoop3.fmu')
model.addConnection(CRef('default', 'A', 'dx1'), CRef('default', 'B', 'x1'))
model.addConnection(CRef('default', 'B', 'dx1'), CRef('default', 'A', 'x1'))

instantiated_model = model.instantiate()
instantiated_model.setResultFile('')
instantiated_model.setStopTime(0.0)
instantiated_model.initialize()

for name in ['A', 'B']:
  for var in ['x1', 'dx1']:
    print(f'{name}.{var}: {instantiated_model.getValue(CRef("default", name, var)):.4f}', flush=True)

instantiated_model.terminate()
instantiated_model.delete()

## Result:
## info:    Alg. loop (size 2/4)
##            model.root.B
##            model.root.A
## info:    No result file will be created
## A.x1: -0.5000
## A.dx1: -0.5000
## B.x1: -0.5000
## B.dx1: -0.5000
## endResult
