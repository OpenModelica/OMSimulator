## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: no
## the FMUs this test loads leak memory inside their own binaries

from OMSimulator import SSP, CRef, Settings, Connector, Causality, SignalType
from OMSimulator.capi import Capi
from OMSimulator.connection import LinearTransformation

Settings.suppressPath = True


# A top-level input that drives components in subsystems through system
# connectors must stay connected after instantiation:
#   in1 -> sub.u -> sub.Gain1.u
#   in1 -[2*x+1]-> outer.u -> outer.inner.u -> outer.inner.Gain2.u
# The value of in1 is changed with the C API, i.e. without
# InstantiatedModel.setValue(). reset() sets it back to the start value.

model = SSP()
root = model.activeVariant.system
root.addConnector(Connector('in1', Causality.input, SignalType.Real))

for path in [('sub',), ('outer',), ('outer', 'inner')]:
  model.addSystem(CRef('default', *path))
  system = root
  for name in path:
    system = system.elements[CRef(name)]
  system.addConnector(Connector('u', Causality.input, SignalType.Real))

model.addResource('../resources/Modelica.Blocks.Math.Gain.fmu', new_name='resources/Gain.fmu')
model.addComponent(CRef('default', 'sub', 'Gain1'), 'resources/Gain.fmu')
model.addComponent(CRef('default', 'outer', 'inner', 'Gain2'), 'resources/Gain.fmu')

model.addConnection(CRef('default', 'in1'), CRef('default', 'sub', 'u'))
model.addConnection(CRef('default', 'sub', 'u'), CRef('default', 'sub', 'Gain1', 'u'))
model.addConnection(CRef('default', 'in1'), CRef('default', 'outer', 'u'))
root.connections[-1].linearTransformation = LinearTransformation(2.0, 1.0)
model.addConnection(CRef('default', 'outer', 'u'), CRef('default', 'outer', 'inner', 'u'))
model.addConnection(CRef('default', 'outer', 'inner', 'u'), CRef('default', 'outer', 'inner', 'Gain2', 'u'))
model.setValue(CRef('default', 'in1'), 3.0)

instantiated_model = model.instantiate()
for call in instantiated_model.dumpApiCalls().splitlines():
  if call.startswith('oms_addConnection('):
    print(call, flush=True)
instantiated_model.setStopTime(1.0)
instantiated_model.setResultFile('InputChainLive1_res.mat')

def printValues(label):
  print(f"info: {label}")
  for signal in [('in1',), ('sub', 'Gain1', 'y'), ('outer', 'inner', 'Gain2', 'y')]:
    print(f"info:    default.{'.'.join(signal)}: {instantiated_model.getValue(CRef('default', *signal))}", flush=True)

instantiated_model.initialize()
printValues('After initialization:')

instantiated_model.stepUntil(0.5)
Capi.setReal('model.root.in1', 5.0)
instantiated_model.simulate()
printValues('After Capi.setReal(model.root.in1, 5.0) and simulation:')

instantiated_model.reset()
instantiated_model.initialize()
instantiated_model.simulate()
printValues('After reset and simulation:')

instantiated_model.terminate()
instantiated_model.delete()


## Result:
## oms_addConnection("model.root.in1", "model.root.sub_Gain1.u", false)
## oms_addConnection("model.root.in1", "model.root.outer_inner_Gain2.u", false)
## info:    Result file: InputChainLive1_res.mat (bufferSize=10)
## info: After initialization:
## info:    default.in1: 3.0
## info:    default.sub.Gain1.y: 3.0
## info:    default.outer.inner.Gain2.y: 7.0
## info: After Capi.setReal(model.root.in1, 5.0) and simulation:
## info:    default.in1: 5.0
## info:    default.sub.Gain1.y: 5.0
## info:    default.outer.inner.Gain2.y: 11.0
## info:    Result file: InputChainLive1_res.mat (bufferSize=10)
## info: After reset and simulation:
## info:    default.in1: 3.0
## info:    default.sub.Gain1.y: 3.0
## info:    default.outer.inner.Gain2.y: 7.0
## endResult
