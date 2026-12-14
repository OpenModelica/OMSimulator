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


# One SSV file mapped with SSM files onto subsystems in a model with two
# solver units. params.ssv: gain = 2, input = 4
#   sub.ssm on sub:     input -[2*x+1]-> u, gain -> Gain1.k
#   outer.ssm on outer: gain -[5*x]-> inner.Gain3.k, gain -> inner.Gain2.k,
#                       input -> inner.u
# sub.u = 9 -> sub.Gain1.u (CS, default oms_ma unit), Gain1.y = 18
# outer.inner.u = 4 -> outer.inner.Gain3.u (CS, k = 10), Gain3.y = 40
# outer.inner.Gain3.y -> outer.inner.Gain2.u (ME, CVODE unit, k = 2), Gain2.y = 80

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
ssv.setValue('gain', 2.0, SignalType.Real)
ssv.setValue('input', 4.0, SignalType.Real)
ssv.export('NestedSystemSSM1.ssv')

ssm = SSM()
ssm.mapParameter('input', 'u', LinearTransformation(2.0, 1.0))
ssm.mapParameter('gain', 'Gain1.k')
ssm.export('NestedSystemSSM1_sub.ssm')

ssm = SSM()
ssm.mapParameter('gain', 'inner.Gain3.k', LinearTransformation(5.0, 0.0))
ssm.mapParameter('gain', 'inner.Gain2.k')
ssm.mapParameter('input', 'inner.u')
ssm.export('NestedSystemSSM1_outer.ssm')

model.addResource('NestedSystemSSM1.ssv', new_name='resources/params.ssv')
model.addResource('NestedSystemSSM1_sub.ssm', new_name='resources/sub.ssm')
model.addResource('NestedSystemSSM1_outer.ssm', new_name='resources/outer.ssm')
model.addSSVReference(CRef('default', 'sub'), 'resources/params.ssv', 'resources/sub.ssm')
model.addSSVReference(CRef('default', 'outer'), 'resources/params.ssv', 'resources/outer.ssm')

model.export('NestedSystemSSM1.ssp')

model2 = SSP('NestedSystemSSM1.ssp')
instantiated_model = model2.instantiate()
instantiated_model.setStopTime(1.0)
instantiated_model.setResultFile('NestedSystemSSM1_res.mat')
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
## info:    Result file: NestedSystemSSM1_res.mat (bufferSize=10)
## info:    default.sub.u: 9.0
## info:    default.sub.Gain1.k: 2.0
## info:    default.sub.Gain1.y: 18.0
## info:    default.outer.inner.u: 4.0
## info:    default.outer.inner.Gain3.k: 10.0
## info:    default.outer.inner.Gain3.y: 40.0
## info:    default.outer.inner.Gain2.k: 2.0
## info:    default.outer.inner.Gain2.y: 80.0
## info:    Final Statistics for 'model.root.cvodeSolver':
##          NumSteps = 1001 NumRhsEvals  = 1002 NumLinSolvSetups = 51
##          NumNonlinSolvIters = 1001 NumNonlinSolvConvFails = 0 NumErrTestFails = 0
## endResult
