## status: correct
## linux-x86_64: no
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: no
## MixedLoop.fmu (resources/MixedLoop.mos) has Windows binaries only

from OMSimulator import SSP, CRef, Settings

Settings.suppressPath = True

# One algebraic loop with both real and boolean connections (issue #1704).
# MixedLoop computes y = 0.5*u + 0.3 + (bin ? 1 : 0) and bout = u > 0.5, so two
# instances back to back give the cycle A.u -> A.bout -> B.bin -> B.y -> A.u.
# The loop must be broken up at its boolean connections and only the real
# part solved, instead of failing with "[getReal] Unknown signal". At the
# consistent solution both booleans are true and y = 2.6.

def run(mode):
  print(f'MixedLoop ({mode})', flush=True)
  model = SSP()
  if mode == 'me':
    model.newSolver({'name': 'solver1', 'method': 'cvode'})
  model.addResource('../resources/MixedLoop.fmu', new_name='resources/MixedLoop.fmu')
  for name in ['A', 'B']:
    model.addComponent(CRef('default', name), 'resources/MixedLoop.fmu').implementation = mode
    if mode == 'me':
      model.setSolver(CRef('default', name), 'solver1')

  model.addConnection(CRef('default', 'A', 'y'), CRef('default', 'B', 'u'))
  model.addConnection(CRef('default', 'B', 'y'), CRef('default', 'A', 'u'))
  model.addConnection(CRef('default', 'A', 'bout'), CRef('default', 'B', 'bin'))
  model.addConnection(CRef('default', 'B', 'bout'), CRef('default', 'A', 'bin'))

  instance = model.instantiate()
  instance.setResultFile('')
  instance.setStopTime(0.1)
  instance.initialize()
  instance.simulate()
  for name in ['A.y', 'B.y', 'A.bout', 'B.bout']:
    value = instance.getValue(CRef('default', *name.split('.')))
    if isinstance(value, float):
      value = round(value, 6)
    print(f'info:    {name} = {value}', flush=True)
  instance.terminate()
  instance.delete()

for mode in ['cs', 'me']:
  run(mode)
## Result:
## MixedLoop (cs)
## info:    Alg. loop broken up at its non-real connection(s):
##            A.bout -> B.bin
##            B.bout -> A.bin
## info:    Alg. loop (size 2/4)
##            model.root.B
##            model.root.A
## info:    No result file will be created
## info:    Alg. loop broken up at its non-real connection(s):
##            A.bout -> B.bin
##            B.bout -> A.bin
## info:    Alg. loop (size 2/4)
##            model.root.B
##            model.root.A
## info:    A.y = 2.6
## info:    B.y = 2.6
## info:    A.bout = True
## info:    B.bout = True
## MixedLoop (me)
## info:    Alg. loop broken up at its non-real connection(s):
##            A.bout -> B.bin
##            B.bout -> A.bin
## info:    Alg. loop (size 2/4)
##            model.root.B
##            model.root.A
## info:    model doesn't contain any continuous state
## info:    maximum step size for 'model.root': 0.001000
## info:    No result file will be created
## info:    Alg. loop (size 2/4)
##            model.root.B
##            model.root.A
## info:    A.y = 2.6
## info:    B.y = 2.6
## info:    A.bout = True
## info:    B.bout = True
## info:    Final Statistics for 'model.root':
##          NumSteps = 101 NumRhsEvals  = 102 NumLinSolvSetups = 6
##          NumNonlinSolvIters = 101 NumNonlinSolvConvFails = 0 NumErrTestFails = 0
## endResult
