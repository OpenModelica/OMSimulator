## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: yes
## macos-x86_64: yes
## asan: yes

from OMSimulator import SSP, SSV, CRef, Settings, Connector, Causality, SignalType

Settings.suppressPath = True


# SSV templates of a nested model. The names in a template are relative to
# the element it is exported for, and include the path of nested elements:
#   default: Gain0, sub (parameter p, Gain1, inner (Gain2))
# Gain0.k is set with an SSV file, the other values inline. u has the start
# value of the FMU.

model = SSP()
root = model.activeVariant.system
model.addResource('../resources/Modelica.Blocks.Math.Gain.fmu', new_name='resources/Gain.fmu')
model.addComponent(CRef('default', 'Gain0'), 'resources/Gain.fmu')
model.addSystem(CRef('default', 'sub'))
model.addSystem(CRef('default', 'sub', 'inner'))
root.elements[CRef('sub')].addConnector(Connector('p', Causality.parameter, SignalType.Real))
model.addComponent(CRef('default', 'sub', 'Gain1'), 'resources/Gain.fmu')
model.addComponent(CRef('default', 'sub', 'inner', 'Gain2'), 'resources/Gain.fmu')

model.setValue(CRef('default', 'sub', 'p'), 7.0)
model.setValue(CRef('default', 'sub', 'Gain1', 'k'), 3.0)
model.setValue(CRef('default', 'sub', 'inner', 'Gain2', 'k'), 4.0)

ssv = SSV()
ssv.setValue('k', 9.0, SignalType.Real)
ssv.export('exportSSVTemplateNested1_Gain0.ssv')
model.addResource('exportSSVTemplateNested1_Gain0.ssv', new_name='resources/Gain0.ssv')
model.addSSVReference(CRef('default', 'Gain0'), 'resources/Gain0.ssv')

def read_file(filename):
  with open(filename, "r") as file:
    print(file.read())

for path in [(), ('sub',), ('sub', 'inner'), ('sub', 'inner', 'Gain2'), ('Gain0',)]:
  filename = 'exportSSVTemplateNested1_' + '_'.join(('default',) + path) + '.ssv'
  print(f"info: Exporting {filename} ...")
  model.exportSSVTemplate(CRef('default', *path), filename)
  read_file(filename)


## Result:
## info: Exporting exportSSVTemplateNested1_default.ssv ...
## <?xml version='1.0' encoding='utf-8'?>
## <ssv:ParameterSet xmlns:ssc="http://ssp-standard.org/SSP1/SystemStructureCommon" xmlns:ssv="http://ssp-standard.org/SSP1/SystemStructureParameterValues" version="2.0" name="parameters">
##   <ssv:Parameters>
##     <ssv:Parameter name="Gain0.u" description="Input signal connector">
##       <ssv:Real value="0.0"/>
##     </ssv:Parameter>
##     <ssv:Parameter name="Gain0.k">
##       <ssv:Real value="9.0"/>
##     </ssv:Parameter>
##     <ssv:Parameter name="sub.p">
##       <ssv:Real value="7.0"/>
##     </ssv:Parameter>
##     <ssv:Parameter name="sub.inner.Gain2.u" description="Input signal connector">
##       <ssv:Real value="0.0"/>
##     </ssv:Parameter>
##     <ssv:Parameter name="sub.inner.Gain2.k">
##       <ssv:Real value="4.0"/>
##     </ssv:Parameter>
##     <ssv:Parameter name="sub.Gain1.u" description="Input signal connector">
##       <ssv:Real value="0.0"/>
##     </ssv:Parameter>
##     <ssv:Parameter name="sub.Gain1.k">
##       <ssv:Real value="3.0"/>
##     </ssv:Parameter>
##   </ssv:Parameters>
## </ssv:ParameterSet>
##
## info: Exporting exportSSVTemplateNested1_default_sub.ssv ...
## <?xml version='1.0' encoding='utf-8'?>
## <ssv:ParameterSet xmlns:ssc="http://ssp-standard.org/SSP1/SystemStructureCommon" xmlns:ssv="http://ssp-standard.org/SSP1/SystemStructureParameterValues" version="2.0" name="parameters">
##   <ssv:Parameters>
##     <ssv:Parameter name="p">
##       <ssv:Real value="7.0"/>
##     </ssv:Parameter>
##     <ssv:Parameter name="inner.Gain2.u" description="Input signal connector">
##       <ssv:Real value="0.0"/>
##     </ssv:Parameter>
##     <ssv:Parameter name="inner.Gain2.k">
##       <ssv:Real value="4.0"/>
##     </ssv:Parameter>
##     <ssv:Parameter name="Gain1.u" description="Input signal connector">
##       <ssv:Real value="0.0"/>
##     </ssv:Parameter>
##     <ssv:Parameter name="Gain1.k">
##       <ssv:Real value="3.0"/>
##     </ssv:Parameter>
##   </ssv:Parameters>
## </ssv:ParameterSet>
##
## info: Exporting exportSSVTemplateNested1_default_sub_inner.ssv ...
## <?xml version='1.0' encoding='utf-8'?>
## <ssv:ParameterSet xmlns:ssc="http://ssp-standard.org/SSP1/SystemStructureCommon" xmlns:ssv="http://ssp-standard.org/SSP1/SystemStructureParameterValues" version="2.0" name="parameters">
##   <ssv:Parameters>
##     <ssv:Parameter name="Gain2.u" description="Input signal connector">
##       <ssv:Real value="0.0"/>
##     </ssv:Parameter>
##     <ssv:Parameter name="Gain2.k">
##       <ssv:Real value="4.0"/>
##     </ssv:Parameter>
##   </ssv:Parameters>
## </ssv:ParameterSet>
##
## info: Exporting exportSSVTemplateNested1_default_sub_inner_Gain2.ssv ...
## <?xml version='1.0' encoding='utf-8'?>
## <ssv:ParameterSet xmlns:ssc="http://ssp-standard.org/SSP1/SystemStructureCommon" xmlns:ssv="http://ssp-standard.org/SSP1/SystemStructureParameterValues" version="2.0" name="parameters">
##   <ssv:Parameters>
##     <ssv:Parameter name="u" description="Input signal connector">
##       <ssv:Real value="0.0"/>
##     </ssv:Parameter>
##     <ssv:Parameter name="k">
##       <ssv:Real value="4.0"/>
##     </ssv:Parameter>
##   </ssv:Parameters>
## </ssv:ParameterSet>
##
## info: Exporting exportSSVTemplateNested1_default_Gain0.ssv ...
## <?xml version='1.0' encoding='utf-8'?>
## <ssv:ParameterSet xmlns:ssc="http://ssp-standard.org/SSP1/SystemStructureCommon" xmlns:ssv="http://ssp-standard.org/SSP1/SystemStructureParameterValues" version="2.0" name="parameters">
##   <ssv:Parameters>
##     <ssv:Parameter name="u" description="Input signal connector">
##       <ssv:Real value="0.0"/>
##     </ssv:Parameter>
##     <ssv:Parameter name="k">
##       <ssv:Real value="9.0"/>
##     </ssv:Parameter>
##   </ssv:Parameters>
## </ssv:ParameterSet>
##
## endResult
