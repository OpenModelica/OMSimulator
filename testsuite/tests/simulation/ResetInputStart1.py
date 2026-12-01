## status: correct
## linux: yes
## ucrt64: yes
## win: yes
## mac: yes
## asan: no
## the FMUs this test loads leak memory inside their own binaries

from OMSimulator import SSP, CRef, Settings, Connector, Causality, SignalType

Settings.suppressPath = True


# A new value of a top-level input must reach the connected FMU input
# when the model is initialized again after a reset:
#   in1 -> Gain.u, Gain.k = 1
# in1 = 3 at the first initialization and 5 after the reset.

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
printValues('After reset and initialization:')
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
## info: After reset and initialization:
## info:    default.in1: 5.0
## info:    default.Gain.u: 5.0
## info:    default.Gain.y: 5.0
## info: After simulation:
## info:    default.in1: 5.0
## info:    default.Gain.u: 5.0
## info:    default.Gain.y: 5.0
## endResult
