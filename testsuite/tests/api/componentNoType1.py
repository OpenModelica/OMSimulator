## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: yes
## macos-x86_64: yes
## asan: yes

import zipfile
from lxml import etree as ET
from OMSimulator import SSP, Settings

Settings.suppressPath = True

# The type of a component is optional and defaults to an FMU. A component with
# a type that is not supported is left out with a warning.

SSD = '''<?xml version="1.0" encoding="UTF-8"?>
<ssd:SystemStructureDescription
  xmlns:ssc="http://ssp-standard.org/SSP1/SystemStructureCommon"
  xmlns:ssd="http://ssp-standard.org/SSP1/SystemStructureDescription"
  version="2.0" name="componentNoType">
  <ssd:System name="default">
    <ssd:Elements>
      <ssd:Component name="noType" source="resources/replaceA.fmu"/>
      <ssd:Component name="withType" type="application/x-fmu-sharedlibrary" source="resources/replaceA.fmu"/>
      <ssd:Component name="package" type="application/x-ssp-package" source="resources/other.ssp"/>
    </ssd:Elements>
  </ssd:System>
  <ssd:DefaultExperiment startTime="0" stopTime="1"/>
</ssd:SystemStructureDescription>
'''

with zipfile.ZipFile('componentNoType1.ssp', 'w') as ssp:
  ssp.writestr('SystemStructure.ssd', SSD)
  ssp.write('../resources/replaceA.fmu', 'resources/replaceA.fmu')

model = SSP('componentNoType1.ssp')
print([str(name) for name in model.activeVariant.system.elements], flush=True)

model.export('componentNoType1_2.ssp')
root = ET.fromstring(zipfile.ZipFile('componentNoType1_2.ssp').read('SystemStructure.ssd'))
for component in root.iter('{http://ssp-standard.org/SSP1/SystemStructureDescription}Component'):
  print(component.get('name'), component.get('type'), component.get('source'), flush=True)

## Result:
## Component 'package' is left out: unsupported type 'application/x-ssp-package'
## ['noType', 'withType']
## noType application/x-fmu-sharedlibrary resources/replaceA.fmu
## withType application/x-fmu-sharedlibrary resources/replaceA.fmu
## endResult
