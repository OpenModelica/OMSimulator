## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: no
## the FMUs this test loads leak memory inside their own binaries

## A failed instantiate() must delete the model it created, so that a model
## with the same name can be instantiated after it.

import re
import zipfile

from OMSimulator import FMU, SSP, CRef, Settings

Settings.suppressPath = True

gain = '../resources/Modelica.Blocks.Math.Gain.fmu'
with zipfile.ZipFile(gain) as zin, zipfile.ZipFile('BadGain.fmu', 'w', zipfile.ZIP_DEFLATED) as zout:
  for item in zin.infolist():
    data = zin.read(item.filename)
    if item.filename == 'modelDescription.xml':
      data, n = re.subn(r'(<InitialUnknowns>\s*<Unknown index=)"2"', r'\1"0"', data.decode())
      assert n == 1
      data = data.encode()
    zout.writestr(item, data)

def runFMU(path):
  print(f'FMU: {path}', flush=True)
  fmu = FMU(path)
  fmu.instanceName = 'gain'
  try:
    fmu.instantiate()
    fmu.delete()
    print('ok', flush=True)
  except Exception as e:
    print(f'Error: {e}', flush=True)

def runSSP(path):
  print(f'SSP: {path}', flush=True)
  model = SSP()
  model.addResource(path, new_name='resources/gain.fmu')
  model.addComponent(CRef('default', 'gain'), 'resources/gain.fmu')
  try:
    instantiated_model = model.instantiate()
    instantiated_model.delete()
    print('ok', flush=True)
  except Exception as e:
    print(f'Error: {e}', flush=True)

runFMU('BadGain.fmu')
runFMU(gain)
runSSP('BadGain.fmu')
runSSP(gain)

## Result:
## FMU: BadGain.fmu
## error:   [initializeDependencyGraph_initialUnknowns] gain: resources/0001_gain.fmu: invalid modelDescription.xml: <InitialUnknowns><Unknown index="0"> is not in the range 1..3
## error:   [NewComponent] gain: Couldn't initialize dependency graph for initial unknowns.
## Error: Failed to add submodel: Status.error
## FMU: ../resources/Modelica.Blocks.Math.Gain.fmu
## ok
## SSP: BadGain.fmu
## error:   [initializeDependencyGraph_initialUnknowns] gain: resources/0003_gain.fmu: invalid modelDescription.xml: <InitialUnknowns><Unknown index="0"> is not in the range 1..3
## error:   [NewComponent] gain: Couldn't initialize dependency graph for initial unknowns.
## Error: Failed to add oms_addSubModel: Status.error
## SSP: ../resources/Modelica.Blocks.Math.Gain.fmu
## ok
## info:    0 warnings
## info:    4 errors
## endResult
