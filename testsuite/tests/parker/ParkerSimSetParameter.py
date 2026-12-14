## status: correct
## linux-x86_64: no
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no

from OMSimulator import SSP, CRef, Settings

Settings.suppressPath = True


# Issue #1550: the fixed parameter interface_model.k_p set after
# instantiate() is used at initialization. A set after initialization is
# rejected with a warning and k_p stays 0.

model = SSP('../resources/ParkerSimPack.ssp')
model.activeVariantName = 'D16_auto_stimuli'
instantiated_model = model.instantiate()
instantiated_model.setResultFile('ParkerSimSetParameter_res.mat')

instantiated_model.setValue(CRef('D16_auto_stimuli', 'interface_model', 'k_p'), 0.0)

instantiated_model.initialize()
print("info: After initialize", flush=True)
print(f"info:    D16_auto_stimuli.interface_model.k_p = {instantiated_model.getValue(CRef('D16_auto_stimuli', 'interface_model', 'k_p'))}", flush=True)
print(f"info:    D16_auto_stimuli.theta = {instantiated_model.getValue(CRef('D16_auto_stimuli', 'theta'))}", flush=True)

instantiated_model.setValue(CRef('D16_auto_stimuli', 'interface_model', 'k_p'), 5.0)
print("info: After setValue after initialize", flush=True)
print(f"info:    D16_auto_stimuli.interface_model.k_p = {instantiated_model.getValue(CRef('D16_auto_stimuli', 'interface_model', 'k_p'))}", flush=True)
print(f"info:    D16_auto_stimuli.theta = {instantiated_model.getValue(CRef('D16_auto_stimuli', 'theta'))}", flush=True)

instantiated_model.terminate()
instantiated_model.delete()


## Result:
## info:    Alg. loop (size 13/57)
##            model.root.valve_model
##            model.root.interface_model
## info:    Result file: ParkerSimSetParameter_res.mat (bufferSize=10)
## info: After initialize
## info:    D16_auto_stimuli.interface_model.k_p = 0.0
## info:    D16_auto_stimuli.theta = 0.0
## RuntimeWarning: Cannot set variable 'k_p' after the FMU is initialized. Only variables with causality='input' or causality='parameter' and variability='tunable' can be set at this stage. Variable 'k_p' has causality='parameter' and variability='fixed'
## info: After setValue after initialize
## info:    D16_auto_stimuli.interface_model.k_p = 0.0
## info:    D16_auto_stimuli.theta = 0.0
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 0
## Setting hidden to 0
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 0
## Setting hidden to 0
## Setting hidden to 0
## Setting hidden to 0
## Setting hidden to 0
## Setting hidden to 0
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## Setting hidden to 1
## endResult
