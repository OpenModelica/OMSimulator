## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: no
## the FMUs this test loads leak memory inside their own binaries

from OMSimulator import SSP, SSV, SSM, CRef, Settings
from OMSimulator.connection import LinearTransformation

Settings.suppressPath = True

# The values are in an SSV file and the mapping is inline in the SSD.
#   gain = 3 -[2*x+1]-> Gain1.k, input = 4 -> Gain1.u, unused = 7 has no target
#   Gain1.y = 28

ssv = SSV()
ssv.setValue('gain', 3.0)
ssv.setValue('input', 4.0)
ssv.setValue('unused', 7.0)
ssv.export('ParameterMapping1.ssv')

ssm = SSM()
ssm.mapParameter('gain', 'Gain1.k', LinearTransformation(2.0, 1.0))
ssm.mapParameter('input', 'Gain1.u')

model = SSP()
model.addResource('../resources/Modelica.Blocks.Math.Gain.fmu', new_name='resources/Gain.fmu')
model.addResource('ParameterMapping1.ssv', new_name='resources/parameters.ssv')
model.addComponent(CRef('default', 'Gain1'), 'resources/Gain.fmu')
model.addSSVReference(CRef('default'), 'resources/parameters.ssv', ssm)
model.export('ParameterMapping1.ssp')

instantiated_model = SSP('ParameterMapping1.ssp').instantiate()
instantiated_model.setResultFile('')
instantiated_model.initialize()
instantiated_model.simulate()
print(f"info:    default.Gain1.k: {instantiated_model.getValue(CRef('default', 'Gain1', 'k'))}", flush=True)
print(f"info:    default.Gain1.u: {instantiated_model.getValue(CRef('default', 'Gain1', 'u'))}", flush=True)
print(f"info:    default.Gain1.y: {instantiated_model.getValue(CRef('default', 'Gain1', 'y'))}", flush=True)
instantiated_model.terminate()
instantiated_model.delete()

## Result:
## info:    No result file will be created
## info:    default.Gain1.k: 7.0
## info:    default.Gain1.u: 4.0
## info:    default.Gain1.y: 28.0
## endResult
