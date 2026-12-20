## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: yes
## macos-x86_64: yes
## asan: yes

## Two FMI 3.0 FMUs are connected in a cycle through Int32 and Float64
## signals. Each FMU declares dependencies="" on its <Output> and
## <InitialUnknown> elements, so there is no algebraic loop at
## initialization and no loop solver reads Int32 signals with getReal (#1726).

import re
import zipfile

from OMSimulator import SSP, CRef, Settings

Settings.suppressPath = True

def makeFMU(src, dst):
  with zipfile.ZipFile(src) as zin, zipfile.ZipFile(dst, 'w', zipfile.ZIP_DEFLATED) as zout:
    for item in zin.infolist():
      data = zin.read(item.filename)
      if item.filename == 'modelDescription.xml':
        data, n = re.subn(r'dependencies="[0-9 ]*"', 'dependencies=""', data.decode())
        assert n == 30
        data = data.encode()
      zout.writestr(item, data)

makeFMU('../resources/Feedthrough3.fmu', 'NoFeedthrough3.fmu')

model = SSP()
model.addResource('NoFeedthrough3.fmu', new_name='resources/NoFeedthrough3.fmu')
model.addComponent(CRef('default', 'A'), 'resources/NoFeedthrough3.fmu')
model.addComponent(CRef('default', 'B'), 'resources/NoFeedthrough3.fmu')

for src, dst in [('A', 'B'), ('B', 'A')]:
  model.addConnection(CRef('default', src, 'Int32_output'), CRef('default', dst, 'Int32_input'))
  model.addConnection(CRef('default', src, 'Float64_continuous_output'), CRef('default', dst, 'Float64_continuous_input'))

instantiated_model = model.instantiate()
instantiated_model.setResultFile('')
instantiated_model.setStopTime(1.0)
instantiated_model.initialize()
print('initialized', flush=True)
instantiated_model.simulate()

for name in ['A', 'B']:
  for var in ['Int32_output', 'Float64_continuous_output']:
    print(f'{name}.{var}: {instantiated_model.getValue(CRef("default", name, var))}', flush=True)

instantiated_model.terminate()
instantiated_model.delete()

## Result:
## warning: Skipping unsupported FMI3 Binary variable: Binary_input
## warning: Skipping unsupported FMI3 Binary variable: Binary_output
## warning: Skipping unsupported FMI3 Binary variable: Binary_input
## warning: Skipping unsupported FMI3 Binary variable: Binary_output
## info:    No result file will be created
## initialized
## A.Int32_output: 0
## A.Float64_continuous_output: 0.0
## B.Int32_output: 0
## B.Float64_continuous_output: 0.0
## info:    4 warnings
## info:    0 errors
## endResult
