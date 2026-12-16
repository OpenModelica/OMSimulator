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


# Top-level connectors in a model with two simulation units:
#   in1 -> csGain.u (CS, default oms_ma unit)
#   csGain.y -> meGain.u (ME, CVODE unit)
#   meGain.y -> out1
# in1 = 3 and csGain.k = 2, so csGain.y = meGain.y = out1 = 6

model = SSP()
root = model.activeVariant.system
root.addConnector(Connector('in1', Causality.input, SignalType.Real))
root.addConnector(Connector('out1', Causality.output, SignalType.Real))
model.addResource('../resources/Modelica.Blocks.Math.Gain.fmu', new_name='resources/Gain.fmu')
model.addComponent(CRef('default', 'csGain'), 'resources/Gain.fmu')
model.addComponent(CRef('default', 'meGain'), 'resources/Gain.fmu')
model.getElement(CRef('default', 'csGain')).implementation = 'cs'
model.getElement(CRef('default', 'meGain')).implementation = 'me'
model.newSolver({'name': 'cvodeSolver', 'method': 'cvode'})
model.setSolver(CRef('default', 'meGain'), 'cvodeSolver')
model.addConnection(CRef('default', 'in1'), CRef('default', 'csGain', 'u'))
model.addConnection(CRef('default', 'csGain', 'y'), CRef('default', 'meGain', 'u'))
model.addConnection(CRef('default', 'meGain', 'y'), CRef('default', 'out1'))
model.setValue(CRef('default', 'in1'), 3.0)
model.setValue(CRef('default', 'csGain', 'k'), 2.0)

instantiated_model = model.instantiate()
instantiated_model.setResultFile('RootConnectorMultipleUnits1_res.mat')
instantiated_model.initialize()
instantiated_model.simulate()
for signal in [('in1',), ('csGain', 'y'), ('meGain', 'y'), ('out1',)]:
  print(f"info:    default.{'.'.join(signal)}: {instantiated_model.getValue(CRef('default', *signal))}", flush=True)
instantiated_model.terminate()
instantiated_model.delete()


## Result:
## info:    model doesn't contain any continuous state
## info:    maximum step size for 'model.root.cvodeSolver': 0.001000
## info:    Result file: RootConnectorMultipleUnits1_res.mat (bufferSize=10)
## info:    default.in1: 3.0
## info:    default.csGain.y: 6.0
## info:    default.meGain.y: 6.0
## info:    default.out1: 6.0
## info:    Final Statistics for 'model.root.cvodeSolver':
##          NumSteps = 1001 NumRhsEvals  = 1002 NumLinSolvSetups = 51
##          NumNonlinSolvIters = 1001 NumNonlinSolvConvFails = 0 NumErrTestFails = 0
## endResult
