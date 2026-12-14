## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: yes
## macos-x86_64: yes
## asan: yes

## FMI 3.0 renamed some capability flags of FMI 2.0, e.g.
## providesDirectionalDerivative to providesDirectionalDerivatives. The FMU
## class has the same properties for both versions.

import zipfile

from OMSimulator import FMU

def makeFMU(src, dst, remove, old, new):
  with zipfile.ZipFile(src) as zin, zipfile.ZipFile(dst, 'w', zipfile.ZIP_DEFLATED) as zout:
    for item in zin.infolist():
      data = zin.read(item.filename)
      if item.filename == 'modelDescription.xml':
        data = data.decode()
        start = data.index(f'<{remove}')
        data = data[:start] + data[data.index('/>', start) + 2:]
        assert data.count(old) == 1
        data = data.replace(old, new).encode()
      zout.writestr(item, data)

## one interface type each, so that both are read on their own
vanDerPol = '../resources/VanDerPol3.fmu'
makeFMU(vanDerPol, 'CS3.fmu', 'ModelExchange', '<CoSimulation', '<CoSimulation')
makeFMU(vanDerPol, 'ME3.fmu', 'CoSimulation', '<ModelExchange', '<ModelExchange')
makeFMU(vanDerPol, 'MEStep3.fmu', 'CoSimulation', '<ModelExchange', '<ModelExchange needsCompletedIntegratorStep="true"')

for path in ['CS3.fmu', 'ME3.fmu', 'MEStep3.fmu', '../resources/Feedthrough3.fmu', '../resources/tank3.fmu']:
  fmu = FMU(path)
  print(f'{path}: FMI {fmu.fmiVersion} {fmu.fmuType}')
  for name in ['canGetAndSetFMUstate', 'canSerializeFMUstate', 'providesDirectionalDerivative', 'completedIntegratorStepNotNeeded']:
    print(f'  {name}: {getattr(fmu, name)}')

## Result:
## CS3.fmu: FMI 3.0 cs
##   canGetAndSetFMUstate: True
##   canSerializeFMUstate: True
##   providesDirectionalDerivative: True
##   completedIntegratorStepNotNeeded: False
## ME3.fmu: FMI 3.0 me
##   canGetAndSetFMUstate: True
##   canSerializeFMUstate: True
##   providesDirectionalDerivative: True
##   completedIntegratorStepNotNeeded: True
## MEStep3.fmu: FMI 3.0 me
##   canGetAndSetFMUstate: True
##   canSerializeFMUstate: True
##   providesDirectionalDerivative: True
##   completedIntegratorStepNotNeeded: False
## ../resources/Feedthrough3.fmu: FMI 3.0 me_cs
##   canGetAndSetFMUstate: True
##   canSerializeFMUstate: True
##   providesDirectionalDerivative: False
##   completedIntegratorStepNotNeeded: True
## ../resources/tank3.fmu: FMI 2.0 cs
##   canGetAndSetFMUstate: True
##   canSerializeFMUstate: True
##   providesDirectionalDerivative: True
##   completedIntegratorStepNotNeeded: False
## endResult
