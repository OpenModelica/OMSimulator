## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: no

from OMSimulator import SSP, CRef, Settings

Settings.suppressPath = True

# Regression test for lookup tables whose signals have very different
# lengths: Gain_res.mat contains the trajectories u/y (502 samples) and
# the constant parameter k (2 samples in the mat file). Fetching all
# signals at every step used to fail with out-of-range errors for k
# because the interpolation cursor was shared across the signals.
# The second model uses a single-row CSV table, i.e. a length-1 series,
# which is a constant signal.

model = SSP()
model.addResource('../resources/Gain_res.mat', new_name='resources/Gain_res.mat')
model.addResource('../resources/Modelica.Blocks.Math.Gain.fmu', new_name='resources/Gain.fmu')
model.addComponent(CRef('default', 'table'), 'resources/Gain_res.mat')
model.addComponent(CRef('default', 'Gain1'), 'resources/Gain.fmu')
model.addConnection(CRef('default', 'table', 'y'), CRef('default', 'Gain1', 'u'))
model.setValue(CRef('default', 'Gain1', 'k'), 2.0)

instantiated_model = model.instantiate()
instantiated_model.setStopTime(1.0)
instantiated_model.setResultFile('matTableSimulation_res.mat')
instantiated_model.initialize()
instantiated_model.simulate()
print(f"info:    default.Gain1.y: {instantiated_model.getValue(CRef('default', 'Gain1', 'y'))}", flush=True)
instantiated_model.terminate()
instantiated_model.delete()

with open('const.csv', 'w') as file:
  file.write('time,u\n0,10\n')

model = SSP()
model.addResource('../resources/Modelica.Blocks.Math.Gain.fmu', new_name='resources/Gain.fmu')
model.addResource('const.csv', new_name='resources/const.csv')
model.addComponent(CRef('default', 'table'), 'resources/const.csv')
model.addComponent(CRef('default', 'Gain1'), 'resources/Gain.fmu')
model.addConnection(CRef('default', 'table', 'u'), CRef('default', 'Gain1', 'u'))
model.setValue(CRef('default', 'Gain1', 'k'), 2.0)

instantiated_model = model.instantiate()
instantiated_model.setStopTime(1.0)
instantiated_model.setFixedStepSize(0.1)
instantiated_model.setResultFile('matTableSimulation_const_res.mat')
instantiated_model.initialize()
instantiated_model.simulate()
print(f"info:    default.Gain1.y: {instantiated_model.getValue(CRef('default', 'Gain1', 'y'))}", flush=True)
instantiated_model.terminate()
instantiated_model.delete()
## Result:
## info:    Result file: matTableSimulation_res.mat (bufferSize=10)
## info:    default.Gain1.y: 0.0
## info:    Result file: matTableSimulation_const_res.mat (bufferSize=10)
## info:    default.Gain1.y: 20.0
## endResult
