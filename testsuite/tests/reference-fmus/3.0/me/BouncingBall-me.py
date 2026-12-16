## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## asan: yes

from OMSimulator import SSP, CRef, Settings, Capi
Settings.suppressPath = True
Capi.setCommandLineOption("--stripRoot=true")

model = SSP()
model.addResource('../../../resources/BouncingBall3.fmu', new_name='resources/BouncingBall3.fmu')
model.addComponent(CRef('default', 'BouncingBall'), 'resources/BouncingBall3.fmu')

solver = {'name' : 'solver',  'method': 'cvode', 'tolerance': 1e-4}
model.newSolver(solver)
model.setSolver(CRef('default', 'BouncingBall'), 'solver')

instantiated_model = model.instantiate()
instantiated_model.setResultFile("BouncingBall-me3.mat")
instantiated_model.setStopTime(3.0)
instantiated_model.setTolerance(1e-5)

instantiated_model.initialize()
instantiated_model.simulate()

instantiated_model.terminate()
instantiated_model.delete()

if 1 == Capi.compareSimulationResults("../../../references/BouncingBall-me.mat", "BouncingBall-me3.mat", "default.BouncingBall.h", "default.BouncingBall.h",1e-4, 1e-4):
  print("signal h is equal")
else:
  print("signal h is not equal")

if 1 == Capi.compareSimulationResults("../../../references/BouncingBall-me.mat", "BouncingBall-me3.mat", "default.BouncingBall.v", "default.BouncingBall.v",1e-4, 1e-4):
  print("signal v is equal")
else:
  print("signal v is not equal")

## Result:
## info:    maximum step size for 'model.root': 0.001000
## info:    Result file: BouncingBall-me3.mat (bufferSize=10)
## info:    Final Statistics for 'model.root':
##          NumSteps = 506 NumRhsEvals  = 507 NumLinSolvSetups = 32
##          NumNonlinSolvIters = 506 NumNonlinSolvConvFails = 0 NumErrTestFails = 0
## signal h is equal
## signal v is equal
## endResult
