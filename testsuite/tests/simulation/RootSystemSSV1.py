## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: no
## the FMUs this test loads leak memory inside their own binaries

from OMSimulator import SSP, SSV, SSM, CRef, Settings, Connector, Causality, SignalType
from OMSimulator.connection import LinearTransformation

Settings.suppressPath = True


# SSV files referenced by the root system in a model with two solver units.
# root.ssv sets values on all levels:
#   in1 = 3, p1 = 4, Gain1.k = 2, sub.u = 5, sub.Gain2.k = 3,
#   outer.inner.Gain3.u = 1
# mapped.ssv (gain = 2) with root.ssm: gain -[5*x]-> outer.inner.Gain3.k
# in1 -> Gain1.u (CS, default oms_ma unit), Gain1.y = 6
# sub.u -> sub.Gain2.u (CS), Gain2.y = 15
# outer.inner.Gain3 (ME, CVODE unit), k = 10, Gain3.y = 10

model = SSP()
root = model.activeVariant.system
root.addConnector(Connector('in1', Causality.input, SignalType.Real))
root.addConnector(Connector('p1', Causality.parameter, SignalType.Real))
model.addSystem(CRef('default', 'sub'))
model.addSystem(CRef('default', 'outer'))
model.addSystem(CRef('default', 'outer', 'inner'))
root.elements[CRef('sub')].addConnector(Connector('u', Causality.input, SignalType.Real))

model.addResource('../resources/Modelica.Blocks.Math.Gain.fmu', new_name='resources/Gain.fmu')
model.addComponent(CRef('default', 'Gain1'), 'resources/Gain.fmu')
model.addComponent(CRef('default', 'sub', 'Gain2'), 'resources/Gain.fmu')
model.addComponent(CRef('default', 'outer', 'inner', 'Gain3'), 'resources/Gain.fmu')
model.getElement(CRef('default', 'Gain1')).implementation = 'cs'
model.getElement(CRef('default', 'sub', 'Gain2')).implementation = 'cs'
model.getElement(CRef('default', 'outer', 'inner', 'Gain3')).implementation = 'me'
model.newSolver({'name': 'cvodeSolver', 'method': 'cvode'})
model.setSolver(CRef('default', 'outer', 'inner', 'Gain3'), 'cvodeSolver')

model.addConnection(CRef('default', 'in1'), CRef('default', 'Gain1', 'u'))
model.addConnection(CRef('default', 'sub', 'u'), CRef('default', 'sub', 'Gain2', 'u'))

ssv = SSV()
ssv.setValue('in1', 3.0, SignalType.Real)
ssv.setValue('p1', 4.0, SignalType.Real)
ssv.setValue('Gain1.k', 2.0, SignalType.Real)
ssv.setValue('sub.u', 5.0, SignalType.Real)
ssv.setValue('sub.Gain2.k', 3.0, SignalType.Real)
ssv.setValue('outer.inner.Gain3.u', 1.0, SignalType.Real)
ssv.export('RootSystemSSV1_root.ssv')

ssv = SSV()
ssv.setValue('gain', 2.0, SignalType.Real)
ssv.export('RootSystemSSV1_mapped.ssv')

ssm = SSM()
ssm.mapParameter('gain', 'outer.inner.Gain3.k', LinearTransformation(5.0, 0.0))
ssm.export('RootSystemSSV1.ssm')

model.addResource('RootSystemSSV1_root.ssv', new_name='resources/root.ssv')
model.addResource('RootSystemSSV1_mapped.ssv', new_name='resources/mapped.ssv')
model.addResource('RootSystemSSV1.ssm', new_name='resources/root.ssm')
model.addSSVReference(CRef('default'), 'resources/root.ssv')
model.addSSVReference(CRef('default'), 'resources/mapped.ssv', 'resources/root.ssm')

model.export('RootSystemSSV1.ssp')

model2 = SSP('RootSystemSSV1.ssp')
instantiated_model = model2.instantiate()
instantiated_model.setStopTime(1.0)
instantiated_model.setResultFile('RootSystemSSV1_res.mat')
instantiated_model.initialize()
instantiated_model.simulate()

signals = [
  ('in1',), ('p1',), ('Gain1', 'k'), ('Gain1', 'y'),
  ('sub', 'u'), ('sub', 'Gain2', 'k'), ('sub', 'Gain2', 'y'),
  ('outer', 'inner', 'Gain3', 'u'), ('outer', 'inner', 'Gain3', 'k'), ('outer', 'inner', 'Gain3', 'y')
]
for signal in signals:
  print(f"info:    default.{'.'.join(signal)}: {instantiated_model.getValue(CRef('default', *signal))}", flush=True)

instantiated_model.terminate()
instantiated_model.delete()


## Result:
## info:    model doesn't contain any continuous state
## info:    maximum step size for 'model.root.cvodeSolver': 0.001000
## info:    Result file: RootSystemSSV1_res.mat (bufferSize=10)
## info:    default.in1: 3.0
## info:    default.p1: 4.0
## info:    default.Gain1.k: 2.0
## info:    default.Gain1.y: 6.0
## info:    default.sub.u: 5.0
## info:    default.sub.Gain2.k: 3.0
## info:    default.sub.Gain2.y: 15.0
## info:    default.outer.inner.Gain3.u: 1.0
## info:    default.outer.inner.Gain3.k: 10.0
## info:    default.outer.inner.Gain3.y: 10.0
## info:    Final Statistics for 'model.root.cvodeSolver':
##          NumSteps = 1001 NumRhsEvals  = 1002 NumLinSolvSetups = 51
##          NumNonlinSolvIters = 1001 NumNonlinSolvConvFails = 0 NumErrTestFails = 0
## endResult
