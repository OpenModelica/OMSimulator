## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## asan: yes

from OMSimulator import SSP, CRef, Settings, Capi
Settings.suppressPath = True
Capi.setCommandLineOption("--stripRoot=true")

model = SSP()
model.addResource('../../../resources/Dahlquist3.fmu', new_name='resources/Dahlquist3.fmu')

model.addComponent(CRef('default', 'Dahlquist'), 'resources/Dahlquist3.fmu')

instantiated_model = model.instantiate()
instantiated_model.setResultFile("Dahlquist-cs3.mat")

instantiated_model.setStopTime(10.0)
instantiated_model.setTolerance(1e-5)

instantiated_model.initialize()
instantiated_model.simulate()

instantiated_model.terminate()
instantiated_model.delete()

if 1 == Capi.compareSimulationResults("../../../references/Dahlquist-cs.mat", "Dahlquist-cs3.mat", "default.Dahlquist.x", "default.Dahlquist.x", 1e-4, 1e-4):
  print("signal x is equal", flush=True)
else:
  print("signal x is not equal", flush=True)

## Result:
## info:    Result file: Dahlquist-cs3.mat (bufferSize=10)
## signal x is equal
## endResult
