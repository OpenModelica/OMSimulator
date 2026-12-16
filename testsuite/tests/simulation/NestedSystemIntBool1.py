## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: yes
## asan: yes

from OMSimulator import SSP, CRef, Settings, Connector, Causality, SignalType

Settings.suppressPath = True


# Integer and Boolean signals through system connectors on one and two levels:
#   intIn -> sub.intIn -> sub.ft1.Int32_input,
#   sub.ft1.Int32_output -> sub.intOut -> intOut1
#   sub.intOut -> outer.intIn -> outer.inner.intIn -> outer.inner.ft2.Int32_input,
#   outer.inner.ft2.Int32_output -> outer.inner.intOut -> outer.intOut -> intOut2
# and the same for Boolean signals (boolIn, boolOut1, boolOut2).

model = SSP()
root = model.activeVariant.system
root.addConnector(Connector('intIn', Causality.input, SignalType.Integer))
root.addConnector(Connector('boolIn', Causality.input, SignalType.Boolean))
for name in ['intOut1', 'intOut2']:
  root.addConnector(Connector(name, Causality.output, SignalType.Integer))
for name in ['boolOut1', 'boolOut2']:
  root.addConnector(Connector(name, Causality.output, SignalType.Boolean))

for path in [('sub',), ('outer',), ('outer', 'inner')]:
  model.addSystem(CRef('default', *path))
  system = root
  for name in path:
    system = system.elements[CRef(name)]
  system.addConnector(Connector('intIn', Causality.input, SignalType.Integer))
  system.addConnector(Connector('intOut', Causality.output, SignalType.Integer))
  system.addConnector(Connector('boolIn', Causality.input, SignalType.Boolean))
  system.addConnector(Connector('boolOut', Causality.output, SignalType.Boolean))

model.addResource('../resources/Feedthrough.fmu', new_name='resources/Feedthrough.fmu')
model.addComponent(CRef('default', 'sub', 'ft1'), 'resources/Feedthrough.fmu')
model.addComponent(CRef('default', 'outer', 'inner', 'ft2'), 'resources/Feedthrough.fmu')
model.getElement(CRef('default', 'sub', 'ft1')).implementation = 'cs'
model.getElement(CRef('default', 'outer', 'inner', 'ft2')).implementation = 'cs'

for kind, port in [('int', 'Int32'), ('bool', 'Boolean')]:
  chain = [
    (('{k}In',), ('sub', '{k}In')),
    (('sub', '{k}In'), ('sub', 'ft1', '{p}_input')),
    (('sub', 'ft1', '{p}_output'), ('sub', '{k}Out')),
    (('sub', '{k}Out'), ('{k}Out1',)),
    (('sub', '{k}Out'), ('outer', '{k}In')),
    (('outer', '{k}In'), ('outer', 'inner', '{k}In')),
    (('outer', 'inner', '{k}In'), ('outer', 'inner', 'ft2', '{p}_input')),
    (('outer', 'inner', 'ft2', '{p}_output'), ('outer', 'inner', '{k}Out')),
    (('outer', 'inner', '{k}Out'), ('outer', '{k}Out')),
    (('outer', '{k}Out'), ('{k}Out2',)),
  ]
  for start, end in chain:
    model.addConnection(CRef('default', *[n.format(k=kind, p=port) for n in start]),
                        CRef('default', *[n.format(k=kind, p=port) for n in end]))

model.setValue(CRef('default', 'intIn'), 7)
model.setValue(CRef('default', 'boolIn'), True)

instantiated_model = model.instantiate()
instantiated_model.setStopTime(1.0)
instantiated_model.setResultFile('NestedSystemIntBool1_res.mat')

signals = [
  ('intIn',), ('sub', 'ft1', 'Int32_output'), ('intOut1',), ('outer', 'inner', 'ft2', 'Int32_output'), ('intOut2',),
  ('boolIn',), ('sub', 'ft1', 'Boolean_output'), ('boolOut1',), ('outer', 'inner', 'ft2', 'Boolean_output'), ('boolOut2',)
]

def printValues(label):
  print(f"info: {label}")
  for signal in signals:
    print(f"info:    default.{'.'.join(signal)}: {instantiated_model.getValue(CRef('default', *signal))}", flush=True)

instantiated_model.initialize()
printValues('After initialization:')

instantiated_model.stepUntil(0.5)
instantiated_model.setValue(CRef('default', 'intIn'), 0)
instantiated_model.setValue(CRef('default', 'boolIn'), False)
instantiated_model.simulate()
printValues('After setValue(intIn, 0), setValue(boolIn, False) and simulation:')

instantiated_model.terminate()
instantiated_model.delete()


## Result:
## info:    Result file: NestedSystemIntBool1_res.mat (bufferSize=10)
## info:    Parameter default.default.sub.ft1.String_parameter will not be stored in the result file, because the signal type is not supported
## info:    Parameter default.default.outer.inner.ft2.String_parameter will not be stored in the result file, because the signal type is not supported
## info: After initialization:
## info:    default.intIn: 7
## info:    default.sub.ft1.Int32_output: 7
## info:    default.intOut1: 7
## info:    default.outer.inner.ft2.Int32_output: 7
## info:    default.intOut2: 7
## info:    default.boolIn: True
## info:    default.sub.ft1.Boolean_output: True
## info:    default.boolOut1: True
## info:    default.outer.inner.ft2.Boolean_output: True
## info:    default.boolOut2: True
## info: After setValue(intIn, 0), setValue(boolIn, False) and simulation:
## info:    default.intIn: 0
## info:    default.sub.ft1.Int32_output: 0
## info:    default.intOut1: 0
## info:    default.outer.inner.ft2.Int32_output: 0
## info:    default.intOut2: 0
## info:    default.boolIn: False
## info:    default.sub.ft1.Boolean_output: False
## info:    default.boolOut1: False
## info:    default.outer.inner.ft2.Boolean_output: False
## info:    default.boolOut2: False
## endResult
