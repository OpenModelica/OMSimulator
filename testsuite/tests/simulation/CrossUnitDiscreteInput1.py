## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: yes
## asan: yes

from OMSimulator import SSP, CRef, Settings

Settings.suppressPath = True


# Discrete inputs of an ME FMU in its own solver unit, driven by a CS FMU in
# the default oms_ma unit:
#   csFt.Float64_discrete_output -> meFt.Float64_discrete_input
#   csFt.Int32_output -> meFt.Int32_input
#   csFt.Boolean_output -> meFt.Boolean_input
# The outputs of meFt go to the CS FMU c in the same unit as csFt. A changed
# input of meFt must give an event before c reads the outputs of meFt.
# The inputs of csFt are changed during the simulation.

model = SSP()
model.addResource('../resources/Feedthrough.fmu', new_name='resources/Feedthrough.fmu')
model.addComponent(CRef('default', 'csFt'), 'resources/Feedthrough.fmu')
model.addComponent(CRef('default', 'meFt'), 'resources/Feedthrough.fmu')
model.addComponent(CRef('default', 'c'), 'resources/Feedthrough.fmu')
model.getElement(CRef('default', 'csFt')).implementation = 'cs'
model.getElement(CRef('default', 'meFt')).implementation = 'me'
model.getElement(CRef('default', 'c')).implementation = 'cs'
model.newSolver({'name': 'cvodeSolver', 'method': 'cvode'})
model.setSolver(CRef('default', 'meFt'), 'cvodeSolver')

for output, input in [('Float64_discrete_output', 'Float64_discrete_input'), ('Int32_output', 'Int32_input'), ('Boolean_output', 'Boolean_input')]:
  model.addConnection(CRef('default', 'csFt', output), CRef('default', 'meFt', input))
  model.addConnection(CRef('default', 'meFt', output), CRef('default', 'c', input))

model.setValue(CRef('default', 'csFt', 'Float64_discrete_input'), 2.5)
model.setValue(CRef('default', 'csFt', 'Int32_input'), 7)
model.setValue(CRef('default', 'csFt', 'Boolean_input'), True)

instantiated_model = model.instantiate()
instantiated_model.setStopTime(1.0)
instantiated_model.setResultFile('CrossUnitDiscreteInput1_res.mat')

def printValues(label):
  print(f"info: {label}")
  for output in ['Float64_discrete_output', 'Int32_output', 'Boolean_output']:
    print(f"info:    default.meFt.{output}: {instantiated_model.getValue(CRef('default', 'meFt', output))}", flush=True)
  for input in ['Float64_discrete_input', 'Int32_input', 'Boolean_input']:
    print(f"info:    default.c.{input}: {instantiated_model.getValue(CRef('default', 'c', input))}", flush=True)

instantiated_model.initialize()
printValues('After initialization:')

instantiated_model.stepUntil(0.5)
printValues('After stepUntil(0.5):')

instantiated_model.setValue(CRef('default', 'csFt', 'Float64_discrete_input'), -1.5)
instantiated_model.setValue(CRef('default', 'csFt', 'Int32_input'), -3)
instantiated_model.setValue(CRef('default', 'csFt', 'Boolean_input'), False)
instantiated_model.stepUntil(0.6)
printValues('After changing the inputs of csFt and stepUntil(0.6):')

instantiated_model.simulate()
printValues('After simulation:')

instantiated_model.terminate()
instantiated_model.delete()


## Result:
## info:    model doesn't contain any continuous state
## info:    maximum step size for 'model.root.cvodeSolver': 0.001000
## info:    Result file: CrossUnitDiscreteInput1_res.mat (bufferSize=10)
## info:    Parameter default.default.csFt.String_parameter will not be stored in the result file, because the signal type is not supported
## info:    Parameter default.default.c.String_parameter will not be stored in the result file, because the signal type is not supported
## info:    Parameter default.default.meFt.String_parameter will not be stored in the result file, because the signal type is not supported
## info: After initialization:
## info:    default.meFt.Float64_discrete_output: 2.5
## info:    default.meFt.Int32_output: 7
## info:    default.meFt.Boolean_output: True
## info:    default.c.Float64_discrete_input: 2.5
## info:    default.c.Int32_input: 7
## info:    default.c.Boolean_input: True
## info: After stepUntil(0.5):
## info:    default.meFt.Float64_discrete_output: 2.5
## info:    default.meFt.Int32_output: 7
## info:    default.meFt.Boolean_output: True
## info:    default.c.Float64_discrete_input: 2.5
## info:    default.c.Int32_input: 7
## info:    default.c.Boolean_input: True
## info: After changing the inputs of csFt and stepUntil(0.6):
## info:    default.meFt.Float64_discrete_output: -1.5
## info:    default.meFt.Int32_output: -3
## info:    default.meFt.Boolean_output: False
## info:    default.c.Float64_discrete_input: -1.5
## info:    default.c.Int32_input: -3
## info:    default.c.Boolean_input: False
## info: After simulation:
## info:    default.meFt.Float64_discrete_output: -1.5
## info:    default.meFt.Int32_output: -3
## info:    default.meFt.Boolean_output: False
## info:    default.c.Float64_discrete_input: -1.5
## info:    default.c.Int32_input: -3
## info:    default.c.Boolean_input: False
## info:    Final Statistics for 'model.root.cvodeSolver':
##          NumSteps = 500 NumRhsEvals  = 501 NumLinSolvSetups = 26
##          NumNonlinSolvIters = 500 NumNonlinSolvConvFails = 0 NumErrTestFails = 0
## endResult
