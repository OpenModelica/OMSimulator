## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: no
## macos-x86_64: no
## asan: no
## the FMUs this test loads leak memory inside their own binaries

import zipfile
from lxml import etree as ET

from OMSimulator import SSP, SSM, CRef, Settings, namespace

Settings.suppressPath = True

# The values are inline in the SSD and the mapping is in an SSM file.
#   gain = 3 -> Gain1.k, input = 4 -> Gain1.u, unused = 7 has no target
#   Gain1.y = 12

ssm = SSM()
ssm.mapParameter('gain', 'Gain1.k')
ssm.mapParameter('input', 'Gain1.u')
ssm.export('ParameterMapping2.ssm')

model = SSP()
model.addResource('../resources/Modelica.Blocks.Math.Gain.fmu', new_name='resources/Gain.fmu')
model.addResource('ParameterMapping2.ssm', new_name='resources/mapping.ssm')
model.addComponent(CRef('default', 'Gain1'), 'resources/Gain.fmu')
model.setValue(CRef('default', 'gain'), 3.0)
model.setValue(CRef('default', 'input'), 4.0)
model.setValue(CRef('default', 'unused'), 7.0)
model.export('ParameterMapping2_exported.ssp')

# OMSimulator exports no SSM file reference for inline values, but other tools
# do. Add it to the exported SSD.
with zipfile.ZipFile('ParameterMapping2_exported.ssp') as source, zipfile.ZipFile('ParameterMapping2.ssp', 'w') as target:
  for name in source.namelist():
    content = source.read(name)
    if name == 'SystemStructure.ssd':
      root = ET.fromstring(content)
      binding = root.find('.//ssd:ParameterBinding', namespaces=namespace.ns)
      ET.SubElement(binding, namespace.tag('ssd', 'ParameterMapping')).set('source', 'resources/mapping.ssm')
      content = ET.tostring(root, encoding='utf-8', xml_declaration=True)
    target.writestr(name, content)

instantiated_model = SSP('ParameterMapping2.ssp').instantiate()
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
## info:    default.Gain1.k: 3.0
## info:    default.Gain1.u: 4.0
## info:    default.Gain1.y: 12.0
## endResult
