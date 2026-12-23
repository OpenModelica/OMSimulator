## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: no

# An SSP file exported with the Python API has no signal filter. It is imported
# with the C API oms_importFile and written again with oms_export: the new file
# has the FMU and a signal filter with the default name, and it can be imported
# and simulated. An SSP file without its FMU is refused by oms_importFile.

import ctypes
import zipfile
from OMSimulator import SSP, CRef, Settings, Capi

Settings.suppressPath = True
Capi.setSuppressPath()

lib = Capi.obj
lib.oms_importFile.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_char_p)]
lib.oms_export.argtypes = [ctypes.c_char_p, ctypes.c_char_p]
lib.oms_getReal.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_double)]
lib.oms_setResultFile.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_int]
for f in ('oms_instantiate', 'oms_initialize', 'oms_simulate', 'oms_terminate', 'oms_delete'):
  getattr(lib, f).argtypes = [ctypes.c_char_p]

model = SSP()
model.addResource('../resources/Modelica.Blocks.Math.Gain.fmu', new_name='resources/Gain.fmu')
model.addComponent(CRef('default', 'Gain1'), 'resources/Gain.fmu')
model.addComponent(CRef('default', 'Gain2'), 'resources/Gain.fmu')
model.addConnection(CRef('default', 'Gain1', 'y'), CRef('default', 'Gain2', 'u'))
model.setValue(CRef('default', 'Gain1', 'u'), 3.0)
model.setValue(CRef('default', 'Gain1', 'k'), 2.0)
model.export('exportFileOMS3_1.ssp')

def files(filename):
  with zipfile.ZipFile(filename) as ssp:
    return sorted(ssp.namelist())

print(f"info:    exportFileOMS3_1.ssp: {files('exportFileOMS3_1.ssp')}", flush=True)

cref = ctypes.c_char_p()
print(f"info:    oms_importFile: {lib.oms_importFile(b'exportFileOMS3_1.ssp', ctypes.byref(cref))}", flush=True)
print(f"info:    oms_export: {lib.oms_export(cref.value, b'exportFileOMS3_2.ssp')}", flush=True)
print(f"info:    oms_delete: {lib.oms_delete(cref.value)}", flush=True)
print(f"info:    exportFileOMS3_2.ssp: {files('exportFileOMS3_2.ssp')}", flush=True)

cref = ctypes.c_char_p()
print(f"info:    oms_importFile: {lib.oms_importFile(b'exportFileOMS3_2.ssp', ctypes.byref(cref))}", flush=True)
model = cref.value
lib.oms_setResultFile(model, b'exportFileOMS3_res.mat', 1)
for f in ('oms_instantiate', 'oms_initialize', 'oms_simulate'):
  print(f"info:    {f}: {getattr(lib, f)(model)}", flush=True)
value = ctypes.c_double()
lib.oms_getReal(model + b'.default.Gain2.y', ctypes.byref(value))
print(f"info:    default.Gain2.y: {value.value}", flush=True)
for f in ('oms_terminate', 'oms_delete'):
  print(f"info:    {f}: {getattr(lib, f)(model)}", flush=True)

## an SSP file without the FMU its components refer to
with zipfile.ZipFile('exportFileOMS3_2.ssp') as ssp, zipfile.ZipFile('exportFileOMS3_3.ssp', 'w') as broken:
  for name in ssp.namelist():
    if not name.endswith('.fmu'):
      broken.writestr(name, ssp.read(name))
cref = ctypes.c_char_p()
print(f"info:    oms_importFile: {lib.oms_importFile(b'exportFileOMS3_3.ssp', ctypes.byref(cref))}", flush=True)

## Result:
## info:    exportFileOMS3_1.ssp: ['SystemStructure.ssd', 'resources/Gain.fmu']
## info:    oms_importFile: 0
## info:    oms_export: 0
## info:    oms_delete: 0
## info:    exportFileOMS3_2.ssp: ['SystemStructure.ssd', 'resources/Gain.fmu', 'resources/signalFilter.xml']
## info:    oms_importFile: 0
## info:    oms_instantiate: 0
## info:    Result file: exportFileOMS3_res.mat (bufferSize=1)
## info:    oms_initialize: 0
## info:    oms_simulate: 0
## info:    default.Gain2.y: 6.0
## info:    oms_terminate: 0
## info:    oms_delete: 0
## error:   [getFmiVersion] failed to extract "modelDescription.xml" from "Gain.fmu"
## info:    oms_importFile: 3
## info:    0 warnings
## info:    1 errors
## endResult
