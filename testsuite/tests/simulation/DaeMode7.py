## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: no
## windows-x86_64-msvc: no
## macos-arm64: no
## macos-x86_64: no
## asan: no

# The system of DaeMode6.py (acausal components connected through their
# terminals, FMUs with x86_64-linux binaries only) through the C API, as a
# C/C++ host application uses it: the SSP file written by the Python API is
# imported with oms_importFile and simulated, and oms_exportSnapshot gives the
# system structure back. The members of the acausal terminals are connectors
# of kind "unspecified" in the SSD file, and an acausal connection is an
# ordinary SSD connection between two of them. The components are in a
# subsystem: oms_importFile takes a root system without solver settings as a
# co-simulation system, and its subsystem as a model exchange system.

import ctypes
from OMSimulator import SSP, CRef, Settings, Capi

Settings.suppressPath = True
Capi.setSuppressPath()

lib = Capi.obj
lib.oms_importFile.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_char_p)]
lib.oms_exportSnapshot.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_char_p)]
lib.oms_getReal.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_double)]
lib.oms_setResultFile.argtypes = [ctypes.c_char_p, ctypes.c_char_p, ctypes.c_int]
lib.oms_setTolerance.argtypes = [ctypes.c_char_p, ctypes.c_double]
for f in ('oms_instantiate', 'oms_initialize', 'oms_simulate', 'oms_terminate', 'oms_delete'):
  getattr(lib, f).argtypes = [ctypes.c_char_p]

model = SSP()
for fmu in ('Boundary', 'Valve', 'Opening'):
  model.addResource(f'../resources/AcausalPorts{fmu}.fmu', new_name=f'resources/AcausalPorts{fmu}.fmu')
model.addSystem(CRef('default', 'sub'))
for (name, fmu) in (('S', 'Boundary'), ('K', 'Boundary'), ('V1', 'Valve'), ('V2', 'Valve'), ('O1', 'Opening'), ('O2', 'Opening')):
  model.addComponent(CRef('default', 'sub', name), f'resources/AcausalPorts{fmu}.fmu')
for i in (1, 2):
  model.addConnection(CRef('default', 'sub', 'S', f'ports[{i}]'), CRef('default', 'sub', f'V{i}', 'a'))
  model.addConnection(CRef('default', 'sub', f'V{i}', 'b'), CRef('default', 'sub', 'K', f'ports[{i}]'))
  model.addConnection(CRef('default', 'sub', f'O{i}', 'y'), CRef('default', 'sub', f'V{i}', 'u'))
model.setValue(CRef('default', 'sub', 'S', 'p'), 2.0)
model.setValue(CRef('default', 'sub', 'S', 'h'), 3.0)
model.setValue(CRef('default', 'sub', 'S', 'Xi'), 0.25)
model.setValue(CRef('default', 'sub', 'O2', 'k'), 2.0)
model.export('DaeMode7.ssp')

cref = ctypes.c_char_p()
print(f"info:    oms_importFile: {lib.oms_importFile(b'DaeMode7.ssp', ctypes.byref(cref))}", flush=True)
model = cref.value

contents = ctypes.c_char_p()
print(f"info:    oms_exportSnapshot: {lib.oms_exportSnapshot(model, ctypes.byref(contents))}", flush=True)
snapshot = contents.value.decode()
print(f"info:    connectors of kind \"unspecified\": {snapshot.count('kind=' + chr(34) + 'unspecified' + chr(34))}", flush=True)
print(f"info:    connections: {snapshot.count('<ssd:Connection')  - snapshot.count('<ssd:Connections')}", flush=True)

lib.oms_setResultFile(model, b'DaeMode7_res.mat', 10)
lib.oms_setTolerance(model, 1e-8)
for f in ('oms_instantiate', 'oms_initialize', 'oms_simulate'):
  print(f"info:    {f}: {getattr(lib, f)(model)}", flush=True)
for signal in ('V1.bal.p', 'V2.bal.p', 'V1.a.m_flow', 'V2.a.m_flow', 'V1.u', 'V2.u', 'V1.hA', 'V2.XiA'):
  value = ctypes.c_double()
  lib.oms_getReal(model + b'.default.sub.' + signal.encode(), ctypes.byref(value))
  print(f"info:    {signal} = {value.value:.5f}", flush=True)
for f in ('oms_terminate', 'oms_delete'):
  print(f"info:    {f}: {getattr(lib, f)(model)}", flush=True)
## Result:
## info:    FMU "S" carries a DAE formulation (fmi-ls-dae 1.0.0-alpha.1): 6 residuals over 0 states and 6 algebraic variables
## info:    FMU "S" is an acausal component (org.openmodelica.fmi-ls-dae-acausal 0.1.0): 2 terminal(s), 2 connector residual(s), 4 stream residual(s)
## info:    FMU "K" carries a DAE formulation (fmi-ls-dae 1.0.0-alpha.1): 6 residuals over 0 states and 6 algebraic variables
## info:    FMU "K" is an acausal component (org.openmodelica.fmi-ls-dae-acausal 0.1.0): 2 terminal(s), 2 connector residual(s), 4 stream residual(s)
## info:    FMU "V1" carries a DAE formulation (fmi-ls-dae 1.0.0-alpha.1): 9 residuals over 1 states and 8 algebraic variables
## info:    FMU "V1" is an acausal component (org.openmodelica.fmi-ls-dae-acausal 0.1.0): 3 terminal(s), 2 connector residual(s), 4 stream residual(s)
## info:    FMU "V2" carries a DAE formulation (fmi-ls-dae 1.0.0-alpha.1): 9 residuals over 1 states and 8 algebraic variables
## info:    FMU "V2" is an acausal component (org.openmodelica.fmi-ls-dae-acausal 0.1.0): 3 terminal(s), 2 connector residual(s), 4 stream residual(s)
## info:    FMU "O1" carries a DAE formulation (fmi-ls-dae 1.0.0-alpha.1): 1 residuals over 1 states and 0 algebraic variables
## info:    FMU "O1" is an acausal component (org.openmodelica.fmi-ls-dae-acausal 0.1.0): 1 terminal(s), 0 connector residual(s)
## info:    FMU "O2" carries a DAE formulation (fmi-ls-dae 1.0.0-alpha.1): 1 residuals over 1 states and 0 algebraic variables
## info:    FMU "O2" is an acausal component (org.openmodelica.fmi-ls-dae-acausal 0.1.0): 1 terminal(s), 0 connector residual(s)
## info:    oms_importFile: 0
## info:    oms_exportSnapshot: 0
## info:    connectors of kind "unspecified": 32
## info:    connections: 18
## info:    oms_instantiate: 0
## info:    system "default.default.sub": 16 acausal connection(s) in 16 connection set(s) replace 8 connector residual(s) and 16 stream residual(s)
## info:    system "default.default.sub" contains a component in DAE mode (fmi-ls-dae); integrating with IDA instead of cvode
## info:    system "default.default.sub": DAE Jacobian 32x32, 236 structural nonzeros, 9 colour(s) — sparse (KLU), one residual evaluation per colour instead of one per unknown
## info:    Result file: DaeMode7_res.mat (bufferSize=10)
## info:    oms_initialize: 0
## info:    oms_simulate: 0
## info:    V1.bal.p = 1.51791
## info:    V2.bal.p = 1.31674
## info:    V1.a.m_flow = 0.48209
## info:    V2.a.m_flow = 0.68326
## info:    V1.u = 0.50000
## info:    V2.u = 2.00000
## info:    V1.hA = 3.00000
## info:    V2.XiA = 0.25000
## info:    Final Statistics for 'default.default.sub':
##          NumSteps = 1056 NumResEvals  = 1060 NumLinSolvSetups = 65
##          NumNonlinSolvIters = 1058 NumNonlinSolvConvFails = 0 NumErrTestFails = 0
## info:    oms_terminate: 0
## info:    oms_delete: 0
## endResult
