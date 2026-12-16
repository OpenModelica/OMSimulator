## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: yes
## asan: yes

from OMSimulator import SSP, SSV, CRef, Settings, Connector, Causality, SignalType

Settings.suppressPath = True


# Top-level inputs with start values from an SSV file are set to 0 and false
# during the simulation:
#   realIn -> ft.Float64_continuous_input, intIn -> ft.Int32_input,
#   boolIn -> ft.Boolean_input

model = SSP()
root = model.activeVariant.system
root.addConnector(Connector('realIn', Causality.input, SignalType.Real))
root.addConnector(Connector('intIn', Causality.input, SignalType.Integer))
root.addConnector(Connector('boolIn', Causality.input, SignalType.Boolean))

model.addResource('../resources/Feedthrough.fmu', new_name='resources/Feedthrough.fmu')
model.addComponent(CRef('default', 'ft'), 'resources/Feedthrough.fmu')
model.addConnection(CRef('default', 'realIn'), CRef('default', 'ft', 'Float64_continuous_input'))
model.addConnection(CRef('default', 'intIn'), CRef('default', 'ft', 'Int32_input'))
model.addConnection(CRef('default', 'boolIn'), CRef('default', 'ft', 'Boolean_input'))

ssv = SSV()
ssv.setValue('realIn', 2.5, SignalType.Real)
ssv.setValue('intIn', 7, SignalType.Integer)
ssv.setValue('boolIn', True, SignalType.Boolean)
ssv.export('SetInputZero1.ssv')
model.addResource('SetInputZero1.ssv', new_name='resources/inputs.ssv')
model.addSSVReference(CRef('default'), 'resources/inputs.ssv')

instantiated_model = model.instantiate()
instantiated_model.setStopTime(1.0)
instantiated_model.setResultFile('SetInputZero1_res.mat')

signals = [
  ('realIn',), ('ft', 'Float64_continuous_output'),
  ('intIn',), ('ft', 'Int32_output'),
  ('boolIn',), ('ft', 'Boolean_output')
]

def printValues(label):
  print(f"info: {label}")
  for signal in signals:
    print(f"info:    default.{'.'.join(signal)}: {instantiated_model.getValue(CRef('default', *signal))}", flush=True)

instantiated_model.initialize()
printValues('After initialization:')

instantiated_model.stepUntil(0.5)
instantiated_model.setValue(CRef('default', 'realIn'), 0.0)
instantiated_model.setValue(CRef('default', 'intIn'), 0)
instantiated_model.setValue(CRef('default', 'boolIn'), False)
instantiated_model.simulate()
printValues('After setting all inputs to 0 or false and simulation:')

instantiated_model.terminate()
instantiated_model.delete()


## Result:
## info:    Result file: SetInputZero1_res.mat (bufferSize=10)
## info:    Parameter default.default.ft.String_parameter will not be stored in the result file, because the signal type is not supported
## info: After initialization:
## info:    default.realIn: 2.5
## info:    default.ft.Float64_continuous_output: 2.5
## info:    default.intIn: 7
## info:    default.ft.Int32_output: 7
## info:    default.boolIn: True
## info:    default.ft.Boolean_output: True
## info: After setting all inputs to 0 or false and simulation:
## info:    default.realIn: 0.0
## info:    default.ft.Float64_continuous_output: 0.0
## info:    default.intIn: 0
## info:    default.ft.Int32_output: 0
## info:    default.boolIn: False
## info:    default.ft.Boolean_output: False
## endResult
