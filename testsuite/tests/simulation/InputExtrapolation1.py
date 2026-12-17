## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## asan: yes

from OMSimulator import SSP, CRef, Settings, Capi
Settings.suppressPath = True
Capi.setCommandLineOption("--stripRoot=true")

# A co-simulation bouncing ball must still bounce with input extrapolation
# (#1755). The ball has no inputs, so each step is done once. A repeated
# step after a state restore lost the bounce, since the Reference FMU does
# not restore its event indicators.
Capi.setCommandLineOption("--inputExtrapolation=true")

model = SSP()
model.addResource('../resources/BouncingBall.fmu', new_name='resources/BouncingBall.fmu')
model.addComponent(CRef('default', 'BouncingBall'), 'resources/BouncingBall.fmu')

instantiated_model = model.instantiate()
instantiated_model.setResultFile("InputExtrapolation1.mat")

instantiated_model.setStopTime(3.0)
instantiated_model.setTolerance(1e-5)

instantiated_model.initialize()
instantiated_model.simulate()

instantiated_model.terminate()
instantiated_model.delete()

if 1 == Capi.compareSimulationResults("../references/BouncingBall-cs.mat", "InputExtrapolation1.mat", "default.BouncingBall.h", "default.BouncingBall.h", 1e-4, 1e-4):
  print("signal h is equal", flush=True)
else:
  print("signal h is not equal", flush=True)

if 1 == Capi.compareSimulationResults("../references/BouncingBall-cs.mat", "InputExtrapolation1.mat", "default.BouncingBall.v", "default.BouncingBall.v", 1e-4, 1e-4):
  print("signal v is equal", flush=True)
else:
  print("signal v is not equal", flush=True)

## Result:
## info:    Result file: InputExtrapolation1.mat (bufferSize=10)
## signal h is equal
## signal v is equal
## endResult
