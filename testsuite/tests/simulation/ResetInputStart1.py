## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: no
## the FMUs this test loads leak memory inside their own binaries

from OMSimulator import SSP, CRef, Settings, Connector, Causality, SignalType

Settings.suppressPath = True


# reset() discards a value set on a top-level input during simulation, and
# initialize() passes a value set after reset() to the connected FMU input:
#   in1 -> Gain.u, Gain.k = 1
# in1 = 3 as start value, 5 during simulation and 7 after the second reset.

model = SSP()
root = model.activeVariant.system
root.addConnector(Connector('in1', Causality.input, SignalType.Real))
model.addResource('../resources/Modelica.Blocks.Math.Gain.fmu', new_name='resources/Gain.fmu')
model.addComponent(CRef('default', 'Gain'), 'resources/Gain.fmu')
model.addConnection(CRef('default', 'in1'), CRef('default', 'Gain', 'u'))
model.setValue(CRef('default', 'in1'), 3.0)

instantiated_model = model.instantiate()
instantiated_model.setStopTime(1.0)
instantiated_model.setResultFile('ResetInputStart1_res.mat')

def printValues(label):
  print(f"info: {label}")
  for signal in [('in1',), ('Gain', 'u'), ('Gain', 'y')]:
    print(f"info:    default.{'.'.join(signal)}: {instantiated_model.getValue(CRef('default', *signal))}", flush=True)

instantiated_model.initialize()
printValues('After initialization:')
instantiated_model.simulate()

instantiated_model.setValue(CRef('default', 'in1'), 5.0)
instantiated_model.reset()
instantiated_model.initialize()
printValues('After setValue(in1, 5), reset and initialization:')
instantiated_model.simulate()
printValues('After simulation:')

instantiated_model.reset()
instantiated_model.setValue(CRef('default', 'in1'), 7.0)
instantiated_model.initialize()
printValues('After reset, setValue(in1, 7) and initialization:')
instantiated_model.simulate()
printValues('After simulation:')

instantiated_model.terminate()
instantiated_model.delete()


## Result:
## info:    Result file: ResetInputStart1_res.mat (bufferSize=10)
## info: After initialization:
## info:    default.in1: 3.0
## info:    default.Gain.u: 3.0
## info:    default.Gain.y: 3.0
## info:    Result file: ResetInputStart1_res.mat (bufferSize=10)
## info: After setValue(in1, 5), reset and initialization:
## info:    default.in1: 3.0
## info:    default.Gain.u: 3.0
## info:    default.Gain.y: 3.0
## info: After simulation:
## info:    default.in1: 3.0
## info:    default.Gain.u: 3.0
## info:    default.Gain.y: 3.0
## info:    Result file: ResetInputStart1_res.mat (bufferSize=10)
## info: After reset, setValue(in1, 7) and initialization:
## info:    default.in1: 7.0
## info:    default.Gain.u: 7.0
## info:    default.Gain.y: 7.0
## info: After simulation:
## info:    default.in1: 7.0
## info:    default.Gain.u: 7.0
## info:    default.Gain.y: 7.0
## endResult
