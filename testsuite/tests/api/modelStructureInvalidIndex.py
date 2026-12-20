## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: yes
## macos-x86_64: yes
## asan: no
## the FMUs this test loads leak memory inside their own binaries

## An invalid index in <ModelStructure> must give an error, not a crash (#1695).

import re
import zipfile

from OMSimulator import FMU, Settings

Settings.suppressPath = True

def makeFMU(src, dst, pattern, replacement):
  with zipfile.ZipFile(src) as zin, zipfile.ZipFile(dst, 'w', zipfile.ZIP_DEFLATED) as zout:
    for item in zin.infolist():
      data = zin.read(item.filename)
      if item.filename == 'modelDescription.xml':
        data, n = re.subn(pattern, replacement, data.decode())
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
    fmu.initialize()
    fmu.terminate()
    fmu.delete()
    print('ok', flush=True)
  except Exception as e:
    print(f'Error: {e}', flush=True)

gain = '../resources/Modelica.Blocks.Math.Gain.fmu'
makeFMU(gain, 'InitialUnknown0.fmu', r'(<InitialUnknowns>\s*<Unknown index=)"2"', r'\1"0"')
makeFMU(gain, 'InitialUnknown99.fmu', r'(<InitialUnknowns>\s*<Unknown index=)"2"', r'\1"99"')
makeFMU(gain, 'Output0.fmu', r'(<Outputs>\s*<Unknown index=)"2"', r'\1"0"')
makeFMU(gain, 'OutputExtra.fmu', r'(<Outputs>\s*)<Unknown', r'\1<Unknown index="1"/><Unknown')
makeFMU('../resources/Feedthrough3.fmu', 'Output3.fmu', r'<Output valueReference="2"', r'<Output valueReference="999"')
makeFMU('../resources/Feedthrough3.fmu', 'InitialUnknown3.fmu', r'<InitialUnknown valueReference="2"', r'<InitialUnknown valueReference="999"')

for path in ['InitialUnknown0.fmu', 'InitialUnknown99.fmu', 'Output0.fmu', 'OutputExtra.fmu']:
  run(path, 'cs')
  run(path, 'me')
run('Output3.fmu', 'cs')
run('Output3.fmu', 'me')
run('InitialUnknown3.fmu', 'cs')
run('InitialUnknown3.fmu', 'me')

## Result:
## InitialUnknown0.fmu (cs)
## error:   [initializeDependencyGraph_initialUnknowns] InitialUnknown0_cs: resources/0001_InitialUnknown0_cs.fmu: invalid modelDescription.xml: <InitialUnknowns><Unknown index="0"> is not in the range 1..3
## error:   [NewComponent] InitialUnknown0_cs: Couldn't initialize dependency graph for initial unknowns.
## Error: Failed to add submodel: Status.error
## InitialUnknown0.fmu (me)
## error:   [initializeDependencyGraph_initialUnknowns] InitialUnknown0_me: resources/0002_InitialUnknown0_me.fmu: invalid modelDescription.xml: <InitialUnknowns><Unknown index="0"> is not in the range 1..3
## error:   [NewComponent] InitialUnknown0_me: Couldn't initialize dependency graph for initial unknowns.
## Error: Failed to add submodel: Status.error
## InitialUnknown99.fmu (cs)
## error:   [initializeDependencyGraph_initialUnknowns] InitialUnknown99_cs: resources/0003_InitialUnknown99_cs.fmu: invalid modelDescription.xml: <InitialUnknowns><Unknown index="99"> is not in the range 1..3
## error:   [NewComponent] InitialUnknown99_cs: Couldn't initialize dependency graph for initial unknowns.
## Error: Failed to add submodel: Status.error
## InitialUnknown99.fmu (me)
## error:   [initializeDependencyGraph_initialUnknowns] InitialUnknown99_me: resources/0004_InitialUnknown99_me.fmu: invalid modelDescription.xml: <InitialUnknowns><Unknown index="99"> is not in the range 1..3
## error:   [NewComponent] InitialUnknown99_me: Couldn't initialize dependency graph for initial unknowns.
## Error: Failed to add submodel: Status.error
## Output0.fmu (cs)
## error:   [initializeDependencyGraph_outputs] Output0_cs: resources/0005_Output0_cs.fmu: invalid modelDescription.xml: <Outputs><Unknown index="0"> does not refer to an output variable
## error:   [NewComponent] Output0_cs: Couldn't initialize dependency graph for simulation unknowns.
## Error: Failed to add submodel: Status.error
## Output0.fmu (me)
## error:   [initializeDependencyGraph_outputs] Output0_me: resources/0006_Output0_me.fmu: invalid modelDescription.xml: <Outputs><Unknown index="0"> does not refer to an output variable
## error:   [NewComponent] Output0_me: Couldn't initialize dependency graph for simulation unknowns.
## Error: Failed to add submodel: Status.error
## OutputExtra.fmu (cs)
## error:   [initializeDependencyGraph_outputs] OutputExtra_cs: resources/0007_OutputExtra_cs.fmu: invalid modelDescription.xml: <Outputs><Unknown index="1"> does not refer to an output variable
## error:   [NewComponent] OutputExtra_cs: Couldn't initialize dependency graph for simulation unknowns.
## Error: Failed to add submodel: Status.error
## OutputExtra.fmu (me)
## error:   [initializeDependencyGraph_outputs] OutputExtra_me: resources/0008_OutputExtra_me.fmu: invalid modelDescription.xml: <Outputs><Unknown index="1"> does not refer to an output variable
## error:   [NewComponent] OutputExtra_me: Couldn't initialize dependency graph for simulation unknowns.
## Error: Failed to add submodel: Status.error
## Output3.fmu (cs)
## warning: Skipping unsupported FMI3 Binary variable: Binary_input
## warning: Skipping unsupported FMI3 Binary variable: Binary_output
## error:   [initializeDependencyGraph_outputs] Output3_cs: resources/0009_Output3_cs.fmu: invalid modelDescription.xml: <Output valueReference="999"> does not refer to an output variable
## error:   [NewComponent] Output3_cs: Couldn't initialize dependency graph for simulation unknowns.
## Error: Failed to add submodel: Status.error
## Output3.fmu (me)
## warning: Skipping unsupported FMI3 Binary variable: Binary_input
## warning: Skipping unsupported FMI3 Binary variable: Binary_output
## error:   [initializeDependencyGraph_outputs] Output3_me: resources/0010_Output3_me.fmu: invalid modelDescription.xml: <Output valueReference="999"> does not refer to an output variable
## error:   [NewComponent] Output3_me: Couldn't initialize dependency graph for simulation unknowns.
## Error: Failed to add submodel: Status.error
## InitialUnknown3.fmu (cs)
## warning: Skipping unsupported FMI3 Binary variable: Binary_input
## warning: Skipping unsupported FMI3 Binary variable: Binary_output
## error:   [initializeDependencyGraph_initialUnknowns] InitialUnknown3_cs: resources/0011_InitialUnknown3_cs.fmu: invalid modelDescription.xml: <InitialUnknown valueReference="999"> does not refer to a variable
## error:   [NewComponent] InitialUnknown3_cs: Couldn't initialize dependency graph for initial unknowns.
## Error: Failed to add submodel: Status.error
## InitialUnknown3.fmu (me)
## warning: Skipping unsupported FMI3 Binary variable: Binary_input
## warning: Skipping unsupported FMI3 Binary variable: Binary_output
## error:   [initializeDependencyGraph_initialUnknowns] InitialUnknown3_me: resources/0012_InitialUnknown3_me.fmu: invalid modelDescription.xml: <InitialUnknown valueReference="999"> does not refer to a variable
## error:   [NewComponent] InitialUnknown3_me: Couldn't initialize dependency graph for initial unknowns.
## Error: Failed to add submodel: Status.error
## info:    8 warnings
## info:    24 errors
## endResult
