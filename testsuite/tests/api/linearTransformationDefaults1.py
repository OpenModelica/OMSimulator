## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: yes
## macos-x86_64: yes
## asan: yes

import zipfile
from lxml import etree as ET
from OMSimulator import SSP, CRef, Settings

Settings.suppressPath = True

# The factor and the offset of an ssc:LinearTransformation are optional and
# default to 1.0 and 0.0, both in a connection and in a parameter mapping.

SSD = '''<?xml version="1.0" encoding="UTF-8"?>
<ssd:SystemStructureDescription
  xmlns:ssc="http://ssp-standard.org/SSP1/SystemStructureCommon"
  xmlns:ssd="http://ssp-standard.org/SSP1/SystemStructureDescription"
  xmlns:ssm="http://ssp-standard.org/SSP1/SystemStructureParameterMapping"
  xmlns:ssv="http://ssp-standard.org/SSP1/SystemStructureParameterValues"
  version="2.0" name="linearTransformationDefaults">
  <ssd:System name="default">
    <ssd:Elements>
      <ssd:Component name="A" type="application/x-fmu-sharedlibrary" source="resources/Feedthrough3.fmu">
        <ssd:Connectors>
          <ssd:Connector name="Float64_continuous_input" kind="input"><ssc:Float64/></ssd:Connector>
          <ssd:Connector name="Float64_continuous_output" kind="output"><ssc:Float64/></ssd:Connector>
        </ssd:Connectors>
        <ssd:ParameterBindings>
          <ssd:ParameterBinding>
            <ssd:ParameterValues>
              <ssv:ParameterSet version="2.0" name="values">
                <ssv:Parameters>
                  <ssv:Parameter name="start"><ssv:Real value="3"/></ssv:Parameter>
                </ssv:Parameters>
              </ssv:ParameterSet>
            </ssd:ParameterValues>
            <ssd:ParameterMapping>
              <ssm:ParameterMapping version="2.0">
                <ssm:MappingEntry source="start" target="Float64_continuous_input">
                  <ssc:LinearTransformation factor="2"/>
                </ssm:MappingEntry>
              </ssm:ParameterMapping>
            </ssd:ParameterMapping>
          </ssd:ParameterBinding>
        </ssd:ParameterBindings>
      </ssd:Component>
      <ssd:Component name="B" type="application/x-fmu-sharedlibrary" source="resources/Feedthrough3.fmu">
        <ssd:Connectors>
          <ssd:Connector name="Float64_continuous_input" kind="input"><ssc:Float64/></ssd:Connector>
        </ssd:Connectors>
      </ssd:Component>
      <ssd:Component name="C" type="application/x-fmu-sharedlibrary" source="resources/Feedthrough3.fmu">
        <ssd:Connectors>
          <ssd:Connector name="Float64_continuous_input" kind="input"><ssc:Float64/></ssd:Connector>
        </ssd:Connectors>
      </ssd:Component>
    </ssd:Elements>
    <ssd:Connections>
      <ssd:Connection startElement="A" startConnector="Float64_continuous_output" endElement="B" endConnector="Float64_continuous_input">
        <ssc:LinearTransformation offset="1"/>
      </ssd:Connection>
      <ssd:Connection startElement="A" startConnector="Float64_continuous_output" endElement="C" endConnector="Float64_continuous_input">
        <ssc:LinearTransformation factor="10"/>
      </ssd:Connection>
    </ssd:Connections>
  </ssd:System>
  <ssd:DefaultExperiment startTime="0" stopTime="0.3"/>
</ssd:SystemStructureDescription>
'''

with zipfile.ZipFile('linearTransformationDefaults1.ssp', 'w') as ssp:
  ssp.writestr('SystemStructure.ssd', SSD)
  ssp.write('../resources/Feedthrough3.fmu', 'resources/Feedthrough3.fmu')

model = SSP('linearTransformationDefaults1.ssp')
model.export('linearTransformationDefaults1_2.ssp')

root = ET.fromstring(zipfile.ZipFile('linearTransformationDefaults1_2.ssp').read('SystemStructure.ssd'))
for node in root.iter('{http://ssp-standard.org/SSP1/SystemStructureCommon}LinearTransformation'):
  print(ET.QName(node.getparent()).localname, dict(node.attrib), flush=True)

instantiated_model = model.instantiate()
instantiated_model.setResultFile('')
instantiated_model.initialize()
instantiated_model.simulate()
for name in ('A', 'B', 'C'):
  value = instantiated_model.getValue(CRef('default', name, 'Float64_continuous_input'))
  print(name, value, flush=True)
instantiated_model.terminate()
instantiated_model.delete()

## Result:
## MappingEntry {'factor': '2', 'offset': '0.0'}
## Connection {'factor': '1.0', 'offset': '1'}
## Connection {'factor': '10', 'offset': '0.0'}
## warning: Skipping unsupported FMI3 Binary variable: Binary_input
## warning: Skipping unsupported FMI3 Binary variable: Binary_output
## warning: Skipping unsupported FMI3 Binary variable: Binary_input
## warning: Skipping unsupported FMI3 Binary variable: Binary_output
## warning: Skipping unsupported FMI3 Binary variable: Binary_input
## warning: Skipping unsupported FMI3 Binary variable: Binary_output
## info:    No result file will be created
## A 6.0
## B 7.0
## C 60.0
## info:    6 warnings
## info:    0 errors
## endResult
