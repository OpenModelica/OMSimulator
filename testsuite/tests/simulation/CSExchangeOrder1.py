## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: yes

from OMSimulator import CRef, SSP, Settings

Settings.suppressPath = True

# Three co-simulation FMUs in a chain A -> B -> C, each y = 2*u (#1554).
# The input of A changes from 0 to 1 before the step from t = 0.1 to 0.2.
#
# After each step, all outputs are read before any input is set. FMI 2.0 does
# not allow to read an output after an input was set and before the next
# doStep (section 4.2.4). Thus, each connection adds one step of delay:
# B.u = 2 at t = 0.2 and C.u = 4 at t = 0.3.

model = SSP()
model.addResource('../resources/Modelica.Blocks.Math.Gain.fmu', new_name='resources/Gain.fmu')
for name in ['A', 'B', 'C']:
  model.addComponent(CRef('default', name), 'resources/Gain.fmu').implementation = 'cs'
  model.setValue(CRef('default', name, 'k'), 2.0)
model.addConnection(CRef('default', 'A', 'y'), CRef('default', 'B', 'u'))
model.addConnection(CRef('default', 'B', 'y'), CRef('default', 'C', 'u'))

instance = model.instantiate()
instance.setFixedStepSize(0.1)
instance.setStopTime(0.4)
instance.setValue(CRef('default', 'A', 'u'), 0.0)
instance.initialize()

def printValues(time):
  values = [f'{name}.{var} = {instance.getValue(CRef("default", name, var))}' for var in ['u', 'y'] for name in ['A', 'B', 'C']]
  print(f'time = {time:.1f}: ' + ', '.join(values), flush=True)

printValues(0.0)
for step in range(1, 5):
  if step == 2:
    instance.setValue(CRef('default', 'A', 'u'), 1.0)
  instance.stepUntil(step / 10)
  printValues(step / 10)

instance.terminate()
instance.delete()
## Result:
## info:    Result file: default_res.mat (bufferSize=10)
## time = 0.0: A.u = 0.0, B.u = 0.0, C.u = 0.0, A.y = 0.0, B.y = 0.0, C.y = 0.0
## time = 0.1: A.u = 0.0, B.u = 0.0, C.u = 0.0, A.y = 0.0, B.y = 0.0, C.y = 0.0
## time = 0.2: A.u = 1.0, B.u = 2.0, C.u = 0.0, A.y = 2.0, B.y = 4.0, C.y = 0.0
## time = 0.3: A.u = 1.0, B.u = 2.0, C.u = 4.0, A.y = 2.0, B.y = 4.0, C.y = 8.0
## time = 0.4: A.u = 1.0, B.u = 2.0, C.u = 4.0, A.y = 2.0, B.y = 4.0, C.y = 8.0
## endResult
