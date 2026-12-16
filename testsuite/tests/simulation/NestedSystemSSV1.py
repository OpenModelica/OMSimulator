## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: no
## the FMUs this test loads leak memory inside their own binaries

from OMSimulator import SSP, SSV, CRef, Settings, Connector, Causality, SignalType

Settings.suppressPath = True


# SSV files referenced by subsystems in a model with two solver units:
#   sub.ssv on sub:                 u = 4, Gain1.k = 2
#   outer.ssv on outer:             inner.Gain2.k = 3
#   inner.ssv on outer.inner:       u = 5, Gain3.k = 10
# sub.u -> sub.Gain1.u (CS, default oms_ma unit), Gain1.y = 8
# outer.inner.u -> outer.inner.Gain3.u (CS, default oms_ma unit), Gain3.y = 50
# outer.inner.Gain3.y -> outer.inner.Gain2.u (ME, CVODE unit), Gain2.y = 150

model = SSP()
root = model.activeVariant.system
model.addSystem(CRef('default', 'sub'))
model.addSystem(CRef('default', 'outer'))
model.addSystem(CRef('default', 'outer', 'inner'))
root.elements[CRef('sub')].addConnector(Connector('u', Causality.input, SignalType.Real))
root.elements[CRef('outer')].elements[CRef('inner')].addConnector(Connector('u', Causality.input, SignalType.Real))

model.addResource('../resources/Modelica.Blocks.Math.Gain.fmu', new_name='resources/Gain.fmu')
model.addComponent(CRef('default', 'sub', 'Gain1'), 'resources/Gain.fmu')
model.addComponent(CRef('default', 'outer', 'inner', 'Gain2'), 'resources/Gain.fmu')
model.addComponent(CRef('default', 'outer', 'inner', 'Gain3'), 'resources/Gain.fmu')
model.getElement(CRef('default', 'sub', 'Gain1')).implementation = 'cs'
model.getElement(CRef('default', 'outer', 'inner', 'Gain2')).implementation = 'me'
model.getElement(CRef('default', 'outer', 'inner', 'Gain3')).implementation = 'cs'
model.newSolver({'name': 'cvodeSolver', 'method': 'cvode'})
model.setSolver(CRef('default', 'outer', 'inner', 'Gain2'), 'cvodeSolver')

model.addConnection(CRef('default', 'sub', 'u'), CRef('default', 'sub', 'Gain1', 'u'))
model.addConnection(CRef('default', 'outer', 'inner', 'u'), CRef('default', 'outer', 'inner', 'Gain3', 'u'))
model.addConnection(CRef('default', 'outer', 'inner', 'Gain3', 'y'), CRef('default', 'outer', 'inner', 'Gain2', 'u'))

ssv = SSV()
ssv.setValue('u', 4.0, SignalType.Real)
ssv.setValue('Gain1.k', 2.0, SignalType.Real)
ssv.export('NestedSystemSSV1_sub.ssv')

ssv = SSV()
ssv.setValue('inner.Gain2.k', 3.0, SignalType.Real)
ssv.export('NestedSystemSSV1_outer.ssv')

ssv = SSV()
ssv.setValue('u', 5.0, SignalType.Real)
ssv.setValue('Gain3.k', 10.0, SignalType.Real)
ssv.export('NestedSystemSSV1_inner.ssv')

for name in ['sub', 'outer', 'inner']:
  model.addResource(f'NestedSystemSSV1_{name}.ssv', new_name=f'resources/{name}.ssv')
model.addSSVReference(CRef('default', 'sub'), 'resources/sub.ssv')
model.addSSVReference(CRef('default', 'outer'), 'resources/outer.ssv')
model.addSSVReference(CRef('default', 'outer', 'inner'), 'resources/inner.ssv')

model.export('NestedSystemSSV1.ssp')

model2 = SSP('NestedSystemSSV1.ssp')
instantiated_model = model2.instantiate()
instantiated_model.setStopTime(1.0)
instantiated_model.setResultFile('NestedSystemSSV1_res.mat')
instantiated_model.initialize()
instantiated_model.simulate()

signals = [
  ('sub', 'u'), ('sub', 'Gain1', 'k'), ('sub', 'Gain1', 'y'),
  ('outer', 'inner', 'u'), ('outer', 'inner', 'Gain3', 'k'), ('outer', 'inner', 'Gain3', 'y'),
  ('outer', 'inner', 'Gain2', 'k'), ('outer', 'inner', 'Gain2', 'y')
]
for signal in signals:
  print(f"info:    default.{'.'.join(signal)}: {instantiated_model.getValue(CRef('default', *signal))}", flush=True)

instantiated_model.terminate()
instantiated_model.delete()


## Result:
## info:    model doesn't contain any continuous state
## info:    maximum step size for 'model.root.cvodeSolver': 0.001000
## info:    Result file: NestedSystemSSV1_res.mat (bufferSize=10)
## info:    default.sub.u: 4.0
## info:    default.sub.Gain1.k: 2.0
## info:    default.sub.Gain1.y: 8.0
## info:    default.outer.inner.u: 5.0
## info:    default.outer.inner.Gain3.k: 10.0
## info:    default.outer.inner.Gain3.y: 50.0
## info:    default.outer.inner.Gain2.k: 3.0
## info:    default.outer.inner.Gain2.y: 150.0
## info:    Final Statistics for 'model.root.cvodeSolver':
##          NumSteps = 1001 NumRhsEvals  = 1002 NumLinSolvSetups = 51
##          NumNonlinSolvIters = 1001 NumNonlinSolvConvFails = 0 NumErrTestFails = 0
## endResult
