## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: no
## the FMUs this test loads leak memory inside their own binaries

from OMSimulator import SSP, CRef, Settings

Settings.suppressPath = True


# A connection between components in two simulation units:
#   csGain (CS, default oms_ma unit) .y -> meGain (ME, CVODE unit) .u
# csGain.u = 3 and csGain.k = 2, so csGain.y = meGain.u = meGain.y = 6

model = SSP()
model.addResource('../resources/Modelica.Blocks.Math.Gain.fmu', new_name='resources/Gain.fmu')
model.addComponent(CRef('default', 'csGain'), 'resources/Gain.fmu')
model.addComponent(CRef('default', 'meGain'), 'resources/Gain.fmu')
model.getElement(CRef('default', 'csGain')).implementation = 'cs'
model.getElement(CRef('default', 'meGain')).implementation = 'me'
model.newSolver({'name': 'cvodeSolver', 'method': 'cvode'})
model.setSolver(CRef('default', 'meGain'), 'cvodeSolver')
model.addConnection(CRef('default', 'csGain', 'y'), CRef('default', 'meGain', 'u'))
model.setValue(CRef('default', 'csGain', 'u'), 3.0)
model.setValue(CRef('default', 'csGain', 'k'), 2.0)

instantiated_model = model.instantiate()
instantiated_model.setResultFile('CrossUnitConnection1_res.mat')
instantiated_model.initialize()
instantiated_model.simulate()
for signal in [('csGain', 'y'), ('meGain', 'u'), ('meGain', 'y')]:
  print(f"info:    default.{'.'.join(signal)}: {instantiated_model.getValue(CRef('default', *signal))}", flush=True)
instantiated_model.terminate()
instantiated_model.delete()


## Result:
## info:    model doesn't contain any continuous state
## info:    maximum step size for 'model.root.cvodeSolver': 0.001000
## info:    Result file: CrossUnitConnection1_res.mat (bufferSize=10)
## info:    default.csGain.y: 6.0
## info:    default.meGain.u: 6.0
## info:    default.meGain.y: 6.0
## info:    Final Statistics for 'model.root.cvodeSolver':
##          NumSteps = 1001 NumRhsEvals  = 1002 NumLinSolvSetups = 51
##          NumNonlinSolvIters = 1001 NumNonlinSolvConvFails = 0 NumErrTestFails = 0
## endResult
