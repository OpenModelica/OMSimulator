## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: no
## the FMUs this test loads leak memory inside their own binaries

from OMSimulator import CRef, Capi, SSP, Settings

Settings.suppressPath = True
Capi.setCommandLineOption('--algLoopSolver=fixedpoint')

# The loop x = x + 1 has no solution, so the initialization fails while the
# FMUs are in initialization mode. terminate() and delete() must still work.
# nls is terminated first, and nls.cs accepts fmi2Terminate in this mode.

def run(fmu, mode):
  print(f'{fmu} ({mode})', flush=True)
  components = {'nls': f'nls.{mode}', 'Sum': 'Modelica.Blocks.Math.Add', 'Feedthrough': fmu}

  model = SSP()
  if mode == 'me':
    model.newSolver({'name': 'solver1', 'method': 'cvode'})
  for name, resource in components.items():
    model.addResource(f'../resources/{resource}.fmu', new_name=f'resources/{resource}.fmu')
    model.addComponent(CRef('default', name), f'resources/{resource}.fmu').implementation = mode
    if mode == 'me':
      model.setSolver(CRef('default', name), 'solver1')
  model.addConnection(CRef('default', 'Sum', 'y'), CRef('default', 'Feedthrough', 'Float64_continuous_input'))
  model.addConnection(CRef('default', 'Feedthrough', 'Float64_continuous_output'), CRef('default', 'Sum', 'u1'))

  instance = model.instantiate()
  instance.setValue(CRef('default', 'Sum', 'u2'), 1.0)
  for name in ['initialize', 'terminate', 'delete']:
    try:
      getattr(instance, name)()
      print(f'{name}: ok', flush=True)
    except RuntimeError as e:
      print(f'{name}: {e}', flush=True)

for fmu in ['Feedthrough', 'Feedthrough3']:
  for mode in ['cs', 'me']:
    run(fmu, mode)
## Result:
## Feedthrough (cs)
## info:    Alg. loop (size 2/4)
##            model.root.Sum
##            model.root.Feedthrough
## error:   [fixPointIteration] max. number of iterations (10) exceeded at time = 0.000000
## error:   [initialize] Initialization of system "model.root" failed
## initialize: Failed to initialize model: Status.error
## terminate: ok
## delete: ok
## Feedthrough (me)
## info:    Alg. loop (size 2/4)
##            model.root.Sum
##            model.root.Feedthrough
## error:   [fixPointIteration] max. number of iterations (10) exceeded at time = 0.000000
## error:   [initialize] Initialization of system "model.root" failed
## initialize: Failed to initialize model: Status.error
## terminate: ok
## delete: ok
## Feedthrough3 (cs)
## warning: Skipping unsupported FMI3 Binary variable: Binary_input
## warning: Skipping unsupported FMI3 Binary variable: Binary_output
## info:    Alg. loop (size 2/4)
##            model.root.Sum
##            model.root.Feedthrough
## error:   [fixPointIteration] max. number of iterations (10) exceeded at time = 0.000000
## error:   [initialize] Initialization of system "model.root" failed
## initialize: Failed to initialize model: Status.error
## terminate: ok
## delete: ok
## Feedthrough3 (me)
## warning: Skipping unsupported FMI3 Binary variable: Binary_input
## warning: Skipping unsupported FMI3 Binary variable: Binary_output
## info:    Alg. loop (size 2/4)
##            model.root.Sum
##            model.root.Feedthrough
## error:   [fixPointIteration] max. number of iterations (10) exceeded at time = 0.000000
## error:   [initialize] Initialization of system "model.root" failed
## initialize: Failed to initialize model: Status.error
## terminate: ok
## delete: ok
## info:    4 warnings
## info:    8 errors
## endResult
