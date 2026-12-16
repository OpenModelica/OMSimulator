## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: yes
## windows-x86_64-msvc: yes
## macos-arm64: yes
## macos-x86_64: yes
## asan: yes

## This example demonstrates how to export an SSD file from an SSP file.
## the main purpose of this example is to parse all the elements in the SSD file
## and export it to a file.

import logging
logging.basicConfig(level=logging.INFO)

from OMSimulator import SSD, SSP, Settings

Settings.suppressPath = True

try :
  model = SSP('../resources/invalidSSD.ssp')
except Exception as e:
  print(f"Error: {e}")

## Result:
## INFO:OMSimulator.ssp:Temporary directory created: <hidden>
## UserWarning: Failed to validate SystemStructure.ssd against schemafile SystemStructureDescription.xsd
## ERROR (line 16, column 0): Element '{http://ssp-standard.org/SSP1/SystemStructureDescription}Connector', attribute 'type': The attribute 'type' is not allowed.
## INFO:OMSimulator.ssp:Temporary directory removed: <hidden>
## endResult
