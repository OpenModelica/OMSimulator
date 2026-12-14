## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: no
## windows-x86_64-msvc: no
## macos-arm64: no
## macos-x86_64: no
## asan: no
## the ECS_HW FMU reads memory that it freed itself (setlocale)

from OMSimulator import SSP, Settings, CRef, Capi

Settings.suppressPath = True
Capi.setCommandLineOption("--wallTime=true --ignoreInitialUnknowns=false")

model = SSP('../resources/embrace.ssp')
model.addResource("../resources/embrace/CONOPS.csv", new_name = "resources/CONOPS.csv")
model.addComponent(CRef('root', 'BC'), "resources/CONOPS.csv")

model.setValue(CRef('root', 'ECS_HW', 'eCS.MaxCoolPower.k'), 5)
model.setValue(CRef('root', 'ECS_HW', 'coolinPackAir.looptype'), 2)
model.setValue(CRef('root', 'ECS_HW', 'phSrc.looptype'), 2)
model.setValue(CRef('root', 'ECS_HW', 'pipeB.looptype'), 2)
model.setValue(CRef('root', 'ECS_HW', 'pipeA.looptype'), 2)


#----------------- Connections to BC files -----------------
#BC -> Consumer
model.addConnection(CRef('root', 'Consumer', 'Alt'), CRef('root', 'BC', 'Alt'))
model.addConnection(CRef('root', 'Consumer', 'Mach'), CRef('root', 'BC', 'Mach'))
model.addConnection(CRef('root', 'Consumer', 'heatLoad'), CRef('root', 'BC', 'heatLoad'))

#BC -> ECS_HW
model.addConnection(CRef('root', 'ECS_HW', 'Alt'), CRef('root', 'BC', 'Alt'))
model.addConnection(CRef('root', 'ECS_HW', 'Mach'), CRef('root', 'BC', 'Mach'))

#BC -> ECS_SW
model.addConnection(CRef('root', 'BC', 'Aircraft_state'), CRef('root', 'AdaptionUnit', 'Aircraft_State'))

#BC -> Atmos
model.addConnection(CRef('root', 'Atmos', 'Alt'), CRef('root', 'BC', 'Alt'))
model.addConnection(CRef('root', 'Atmos', 'Ma'), CRef('root', 'BC', 'Mach'))


instantiated_model = model.instantiate() ## internally generate the json file and also set the model state like virgin,

## simulation settings
instantiated_model.setResultFile("embrace1_res.mat")
instantiated_model.setStopTime(12.0)
instantiated_model.setFixedStepSize(1e-3)
instantiated_model.setLoggingInterval(1)

instantiated_model.initialize()
print("info:    Initialize:")

print(f"info:      embrace.root.ECS_HW.coolinPackAir.looptype:  {instantiated_model.getValue(CRef('root', 'ECS_HW', 'coolinPackAir.looptype'))}")
print(f"info:      embrace.root.ECS_HW.eCS.MaxCoolPower.k    :  {instantiated_model.getValue(CRef('root', 'ECS_HW', 'eCS.MaxCoolPower.k'))}")
print(f"info:      embrace.root.ECS_HW.pipeC.L               :  {instantiated_model.getValue(CRef('root', 'ECS_HW', 'pipeC.L'))}")
print(f"info:      embrace.root.ECS_HW.pipeB.L               :  {instantiated_model.getValue(CRef('root', 'ECS_HW', 'pipeB.L'))}")
print(f"info:      embrace.root.ECS_HW.pipeA.L               :  {instantiated_model.getValue(CRef('root', 'ECS_HW', 'pipeA.L'))}")

instantiated_model.simulate()
instantiated_model.terminate()
instantiated_model.delete()

## Result:
## info:    Result file: embrace1_res.mat (bufferSize=10)
## info:    Initialize:
## info:      embrace.root.ECS_HW.coolinPackAir.looptype:  2
## info:      embrace.root.ECS_HW.eCS.MaxCoolPower.k    :  5.0
## info:      embrace.root.ECS_HW.pipeC.L               :  1.0
## info:      embrace.root.ECS_HW.pipeB.L               :  0.976535328081166
## info:      embrace.root.ECS_HW.pipeA.L               :  0.976535328081166
## endResult
