## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: yes
## macos-x86_64: yes
## asan: yes

## A derivative attribute that refers to no variable must give a clear error.

import re
import zipfile

from OMSimulator import FMU

def makeFMU(src, dst, pattern, replacement):
  with zipfile.ZipFile(src) as zin, zipfile.ZipFile(dst, 'w', zipfile.ZIP_DEFLATED) as zout:
    for item in zin.infolist():
      data = zin.read(item.filename)
      if item.filename == 'modelDescription.xml':
        data, n = re.subn(pattern, replacement, data.decode())
        assert n == 1
        data = data.encode()
      zout.writestr(item, data)

makeFMU('../resources/Modelica.Blocks.Continuous.Integrator.fmu', 'BadDerivative2.fmu', r'derivative="1"', r'derivative="99"')
makeFMU('../resources/Dahlquist3.fmu', 'BadDerivative3.fmu', r'derivative="1"', r'derivative="99"')

for path in ['BadDerivative2.fmu', 'BadDerivative3.fmu']:
  try:
    FMU(path)
  except Exception as e:
    print(f'Error: {e}', flush=True)

## Result:
## Error: invalid modelDescription.xml in BadDerivative2.fmu: der(_D_outputAlias_y) has derivative="99", which is not the index of a variable
## Error: invalid modelDescription.xml in BadDerivative3.fmu: der(x) has derivative="99", which is not the value reference of a variable
## endResult
