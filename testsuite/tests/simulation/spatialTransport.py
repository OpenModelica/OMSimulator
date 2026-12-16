## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: no
## windows-x86_64-msvc: no
## macos-arm64: no
## macos-x86_64: no
## the checked-in FMU carries linux64 binaries only; rebuild it with more
## platforms in resources/SpatialTransport.mos to widen this

from OMSimulator import FMU, Settings

Settings.suppressPath = True

# out1 is the inflow sin(time) delayed by 0.1 s, and der(y) = out1. The FMU
# stores the transport history in fmi2CompletedIntegratorStep and returns
# fmi2Discard for derivatives that need history beyond it. The communication
# step is longer than the delay, so this works only if CVode calls
# fmi2CompletedIntegratorStep after each of its steps.

model = FMU('../resources/SpatialTransport.fmu')
model.mode = 'me'
model.instantiate()
model.setResultFile('')
model.setStopTime(2.0)
model.setStepSize(0.5)
model.setTolerance(1e-6)
model.setSolver('cvode')
model.initialize()
model.simulate()

print(f"info:    out1: {model.getValue('out1'):.4f}", flush=True)
print(f"info:    y: {model.getValue('y'):.4f}", flush=True)

model.terminate()
model.delete()

## Result:
## info:    maximum step size for 'SpatialTransport.root': 0.500000
## info:    No result file will be created
## error:   [fmi2logger] [fmi2Discard] SpatialTransport/logFmi2Call: fmi2GetDerivatives: spatialDistribution transport history exhausted at time 2; use smaller integration steps.
## error:   [getDerivatives] fmi2_getDerivatives failed for FMU "SpatialTransport.root.SpatialTransport"
## info:    out1: 0.9462
## info:    y: 1.3230
## info:    Final Statistics for 'SpatialTransport.root':
##          NumSteps = 77 NumRhsEvals  = 120 NumLinSolvSetups = 34
##          NumNonlinSolvIters = 118 NumNonlinSolvConvFails = 1 NumErrTestFails = 11
## info:    0 warnings
## info:    2 errors
## endResult
