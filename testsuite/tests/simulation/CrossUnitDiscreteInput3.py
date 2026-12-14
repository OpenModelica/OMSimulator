## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: no
## windows-x86_64-msvc: no
## macos-arm64: no
## macos-x86_64: no
## asan: no

from OMSimulator import SSP, CRef, Settings

Settings.suppressPath = True


# CrossUnitDiscreteInput1.py with IDA instead of CVODE:
#   csFt (CS) -> meFt (ME, cvodeSolver) -> c (CS)
# for Float64_discrete, Int32 and Boolean signals.
# The unit also holds DaeLoopA (see DaeMode1.py) in DAE mode, so the system
# integrates with IDA instead of CVODE. u = 0.5, i.e. x(t) = 0.5 + 0.5*exp(-t).

model = SSP()
model.addResource('../resources/Feedthrough.fmu', new_name='resources/Feedthrough.fmu')
model.addResource('../resources/DaeLoopA.fmu', new_name='resources/DaeLoopA.fmu')
model.addComponent(CRef('default', 'csFt'), 'resources/Feedthrough.fmu')
model.addComponent(CRef('default', 'meFt'), 'resources/Feedthrough.fmu')
model.addComponent(CRef('default', 'c'), 'resources/Feedthrough.fmu')
model.addComponent(CRef('default', 'A'), 'resources/DaeLoopA.fmu')
model.getElement(CRef('default', 'csFt')).implementation = 'cs'
model.getElement(CRef('default', 'meFt')).implementation = 'me'
model.getElement(CRef('default', 'c')).implementation = 'cs'
model.newSolver({'name': 'cvodeSolver', 'method': 'cvode'})
model.setSolver(CRef('default', 'meFt'), 'cvodeSolver')
model.setSolver(CRef('default', 'A'), 'cvodeSolver')

for output, input in [('Float64_discrete_output', 'Float64_discrete_input'), ('Int32_output', 'Int32_input'), ('Boolean_output', 'Boolean_input')]:
  model.addConnection(CRef('default', 'csFt', output), CRef('default', 'meFt', input))
  model.addConnection(CRef('default', 'meFt', output), CRef('default', 'c', input))

model.setValue(CRef('default', 'csFt', 'Float64_discrete_input'), 2.5)
model.setValue(CRef('default', 'csFt', 'Int32_input'), 7)
model.setValue(CRef('default', 'csFt', 'Boolean_input'), True)
model.setValue(CRef('default', 'A', 'u'), 0.5)

instantiated_model = model.instantiate()
instantiated_model.setStopTime(1.0)
instantiated_model.setResultFile('CrossUnitDiscreteInput3_res.mat')

def printValues(label):
  print(f"info: {label}")
  for output in ['Float64_discrete_output', 'Int32_output', 'Boolean_output']:
    print(f"info:    default.meFt.{output}: {instantiated_model.getValue(CRef('default', 'meFt', output))}", flush=True)
  for input in ['Float64_discrete_input', 'Int32_input', 'Boolean_input']:
    print(f"info:    default.c.{input}: {instantiated_model.getValue(CRef('default', 'c', input))}", flush=True)
  print(f"info:    default.A.x: {instantiated_model.getValue(CRef('default', 'A', 'x')):.4f}", flush=True)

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
## info:    FMU "A" carries a DAE formulation (fmi-ls-dae 1.0.0-alpha.1): 3 residuals over 1 states and 2 algebraic variables
## info:    system "model.root.cvodeSolver" contains a component in DAE mode (fmi-ls-dae); integrating with IDA instead of cvode
## info:    system "model.root.cvodeSolver": DAE Jacobian 3x3, 6 structural nonzeros, 3 colour(s) — sparse (KLU), one residual evaluation per colour instead of one per unknown
## info:    Result file: CrossUnitDiscreteInput3_res.mat (bufferSize=10)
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
## info:    default.A.x: 1.0000
## info: After stepUntil(0.5):
## info:    default.meFt.Float64_discrete_output: 2.5
## info:    default.meFt.Int32_output: 7
## info:    default.meFt.Boolean_output: True
## info:    default.c.Float64_discrete_input: 2.5
## info:    default.c.Int32_input: 7
## info:    default.c.Boolean_input: True
## info:    default.A.x: 0.8033
## info: After changing the inputs of csFt and stepUntil(0.6):
## info:    default.meFt.Float64_discrete_output: -1.5
## info:    default.meFt.Int32_output: -3
## info:    default.meFt.Boolean_output: False
## info:    default.c.Float64_discrete_input: -1.5
## info:    default.c.Int32_input: -3
## info:    default.c.Boolean_input: False
## info:    default.A.x: 0.7744
## info: After simulation:
## info:    default.meFt.Float64_discrete_output: -1.5
## info:    default.meFt.Int32_output: -3
## info:    default.meFt.Boolean_output: False
## info:    default.c.Float64_discrete_input: -1.5
## info:    default.c.Int32_input: -3
## info:    default.c.Boolean_input: False
## info:    default.A.x: 0.6839
## info:    Final Statistics for 'model.root.cvodeSolver':
##          NumSteps = 545 NumResEvals  = 547 NumLinSolvSetups = 56
##          NumNonlinSolvIters = 545 NumNonlinSolvConvFails = 0 NumErrTestFails = 0
## endResult
