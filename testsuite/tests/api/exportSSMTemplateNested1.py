## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: yes
## macos-x86_64: yes
## asan: yes

from OMSimulator import SSP, CRef, Settings, Connector, Causality, SignalType

Settings.suppressPath = True


# SSM templates of a nested model. The targets in a template are relative to
# the element it is exported for, and include the path of nested elements:
#   default: parameter p0, Gain0, sub (parameter p, Gain1, inner (Gain2))

model = SSP()
root = model.activeVariant.system
root.addConnector(Connector('p0', Causality.parameter, SignalType.Real))
model.addResource('../resources/Modelica.Blocks.Math.Gain.fmu', new_name='resources/Gain.fmu')
model.addComponent(CRef('default', 'Gain0'), 'resources/Gain.fmu')
model.addSystem(CRef('default', 'sub'))
model.addSystem(CRef('default', 'sub', 'inner'))
root.elements[CRef('sub')].addConnector(Connector('p', Causality.parameter, SignalType.Real))
model.addComponent(CRef('default', 'sub', 'Gain1'), 'resources/Gain.fmu')
model.addComponent(CRef('default', 'sub', 'inner', 'Gain2'), 'resources/Gain.fmu')

def read_file(filename):
  with open(filename, "r") as file:
    print(file.read())

for path in [(), ('sub',), ('sub', 'inner'), ('sub', 'inner', 'Gain2'), ('Gain0',)]:
  filename = 'exportSSMTemplateNested1_' + '_'.join(('default',) + path) + '.ssm'
  print(f"info: Exporting {filename} ...")
  model.exportSSMTemplate(CRef('default', *path), filename)
  read_file(filename)


## Result:
## info: Exporting exportSSMTemplateNested1_default.ssm ...
## <?xml version='1.0' encoding='utf-8'?>
## <ssm:ParameterMapping xmlns:ssc="http://ssp-standard.org/SSP1/SystemStructureCommon" xmlns:ssm="http://ssp-standard.org/SSP1/SystemStructureParameterMapping" version="2.0">
##   <ssm:MappingEntry source="" target="p0"/>
##   <ssm:MappingEntry source="" target="Gain0.u"/>
##   <ssm:MappingEntry source="" target="Gain0.y"/>
##   <ssm:MappingEntry source="" target="Gain0.k"/>
##   <ssm:MappingEntry source="" target="sub.p"/>
##   <ssm:MappingEntry source="" target="sub.inner.Gain2.u"/>
##   <ssm:MappingEntry source="" target="sub.inner.Gain2.y"/>
##   <ssm:MappingEntry source="" target="sub.inner.Gain2.k"/>
##   <ssm:MappingEntry source="" target="sub.Gain1.u"/>
##   <ssm:MappingEntry source="" target="sub.Gain1.y"/>
##   <ssm:MappingEntry source="" target="sub.Gain1.k"/>
## </ssm:ParameterMapping>
##
## info: Exporting exportSSMTemplateNested1_default_sub.ssm ...
## <?xml version='1.0' encoding='utf-8'?>
## <ssm:ParameterMapping xmlns:ssc="http://ssp-standard.org/SSP1/SystemStructureCommon" xmlns:ssm="http://ssp-standard.org/SSP1/SystemStructureParameterMapping" version="2.0">
##   <ssm:MappingEntry source="" target="p"/>
##   <ssm:MappingEntry source="" target="inner.Gain2.u"/>
##   <ssm:MappingEntry source="" target="inner.Gain2.y"/>
##   <ssm:MappingEntry source="" target="inner.Gain2.k"/>
##   <ssm:MappingEntry source="" target="Gain1.u"/>
##   <ssm:MappingEntry source="" target="Gain1.y"/>
##   <ssm:MappingEntry source="" target="Gain1.k"/>
## </ssm:ParameterMapping>
##
## info: Exporting exportSSMTemplateNested1_default_sub_inner.ssm ...
## <?xml version='1.0' encoding='utf-8'?>
## <ssm:ParameterMapping xmlns:ssc="http://ssp-standard.org/SSP1/SystemStructureCommon" xmlns:ssm="http://ssp-standard.org/SSP1/SystemStructureParameterMapping" version="2.0">
##   <ssm:MappingEntry source="" target="Gain2.u"/>
##   <ssm:MappingEntry source="" target="Gain2.y"/>
##   <ssm:MappingEntry source="" target="Gain2.k"/>
## </ssm:ParameterMapping>
##
## info: Exporting exportSSMTemplateNested1_default_sub_inner_Gain2.ssm ...
## <?xml version='1.0' encoding='utf-8'?>
## <ssm:ParameterMapping xmlns:ssc="http://ssp-standard.org/SSP1/SystemStructureCommon" xmlns:ssm="http://ssp-standard.org/SSP1/SystemStructureParameterMapping" version="2.0">
##   <ssm:MappingEntry source="" target="u"/>
##   <ssm:MappingEntry source="" target="y"/>
##   <ssm:MappingEntry source="" target="k"/>
## </ssm:ParameterMapping>
##
## info: Exporting exportSSMTemplateNested1_default_Gain0.ssm ...
## <?xml version='1.0' encoding='utf-8'?>
## <ssm:ParameterMapping xmlns:ssc="http://ssp-standard.org/SSP1/SystemStructureCommon" xmlns:ssm="http://ssp-standard.org/SSP1/SystemStructureParameterMapping" version="2.0">
##   <ssm:MappingEntry source="" target="u"/>
##   <ssm:MappingEntry source="" target="y"/>
##   <ssm:MappingEntry source="" target="k"/>
## </ssm:ParameterMapping>
##
## endResult
