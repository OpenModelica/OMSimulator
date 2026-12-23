## status: correct
## linux-x86_64: yes
## windows-x86_64-mingw: no
## windows-x86_64-msvc: no
## macos-arm64: no
## macos-x86_64: no
## asan: no

from OMSimulator import SSP, CRef, Settings

Settings.suppressPath = True

# Acausal components as those of Modelica.Fluid, each a separate FMU:
#  - Boundary has an array of connectors: every element is a terminal (ports[1]);
#  - the connector has an array stream variable: one inStream variable and one
#    stream residual per element (Xi_outflow[1]);
#  - Valve has a signal input next to its acausal terminals, and Opening has
#    only a signal output. The members of such a terminal are inputs or outputs:
#    it is an ordinary signal connection, not an acausal one.
#
# The FMUs are exported by OpenModelica with
# --simCodeTarget=C --daeMode --fmuAcausalComponent, so they only carry
# x86_64-linux binaries:
#
#   package AcausalPorts
#     connector Port
#       Real p;
#       flow Real m_flow;
#       stream Real h_outflow;
#       stream Real Xi_outflow[1];
#     end Port;
#     connector RealInput = input Real;
#     connector RealOutput = output Real;
#
#     model Boundary "a fixed pressure, specific enthalpy and composition at an array of ports"
#       parameter Integer nPorts = 2;
#       parameter Real p = 1, h = 0, Xi = 0.5;
#       Port ports[nPorts];
#     protected
#       input Real p_internal "as the conditional inputs of the Modelica.Fluid sources";
#     equation
#       p_internal = p;
#       for i in 1:nPorts loop
#         ports[i].p = p_internal;
#         ports[i].h_outflow = h;
#         ports[i].Xi_outflow = {Xi};
#       end for;
#     end Boundary;
#
#     model Balance
#       Real p(start = 1, fixed = true);
#       Real m_flow;
#     equation
#       der(p) = m_flow;
#     end Balance;
#
#     model Valve "a volume between a fixed resistance and one with the conductance u"
#       Port a, b;
#       RealInput u;
#       Real hA = inStream(a.h_outflow);
#       Real XiA = inStream(a.Xi_outflow[1]);
#     protected
#       Balance bal;
#     equation
#       bal.m_flow = a.m_flow + b.m_flow;
#       a.m_flow = a.p - bal.p;
#       b.m_flow = u*(b.p - bal.p);
#       a.h_outflow = inStream(b.h_outflow);
#       b.h_outflow = inStream(a.h_outflow);
#       a.Xi_outflow = inStream(b.Xi_outflow);
#       b.Xi_outflow = inStream(a.Xi_outflow);
#     end Valve;
#
#     model Opening "a signal source: its only terminal is not acausal"
#       parameter Real k = 0.5;
#       RealOutput y;
#     protected
#       Real x(start = 0, fixed = true);
#     equation
#       der(x) = k - x;
#       y = k;
#     end Opening;
#   end AcausalPorts;
#
# S (p = 2, h = 3, Xi = 0.25) -> V1 and V2 -> K (p = 1), with u = 0.5 for V1 and
# u = 2 for V2: der(p) = (2 - p) + u*(1 - p) in each valve, with p(0) = 1, so
#   V1: p(1) = 5/3 - 2/3*exp(-3/2) = 1.517913
#   V2: p(1) = 4/3 - 1/3*exp(-3)   = 1.316738
# and both valves see the specific enthalpy and the composition of S.
model = SSP()
for fmu in ('Boundary', 'Valve', 'Opening'):
  model.addResource(f'../resources/AcausalPorts{fmu}.fmu', new_name=f'resources/AcausalPorts{fmu}.fmu')
for (name, fmu) in (('S', 'Boundary'), ('K', 'Boundary'), ('V1', 'Valve'), ('V2', 'Valve'), ('O1', 'Opening'), ('O2', 'Opening')):
  model.addComponent(CRef('default', name), f'resources/AcausalPorts{fmu}.fmu')
for i in (1, 2):
  model.addConnection(CRef('default', 'S', f'ports[{i}]'), CRef('default', f'V{i}', 'a'))
  model.addConnection(CRef('default', f'V{i}', 'b'), CRef('default', 'K', f'ports[{i}]'))
  model.addConnection(CRef('default', f'O{i}', 'y'), CRef('default', f'V{i}', 'u'))
model.export('DaeMode6.ssp')

instantiated_model = SSP('DaeMode6.ssp').instantiate()
instantiated_model.setValue(CRef('default', 'S', 'p'), 2.0)
instantiated_model.setValue(CRef('default', 'S', 'h'), 3.0)
instantiated_model.setValue(CRef('default', 'S', 'Xi'), 0.25)
instantiated_model.setValue(CRef('default', 'O2', 'k'), 2.0)
instantiated_model.setResultFile('DaeMode6_res.mat')
instantiated_model.setTolerance(1e-8)
instantiated_model.initialize()
instantiated_model.simulate()
for name in (('V1', 'bal.p'), ('V2', 'bal.p'), ('V1', 'a.m_flow'), ('V2', 'a.m_flow'), ('V1', 'u'), ('V2', 'u'), ('V1', 'hA'), ('V2', 'XiA')):
  print(f"info: {'.'.join(name)} = {instantiated_model.getValue(CRef('default', *name)):.5f}", flush=True)
instantiated_model.terminate()
instantiated_model.delete()
## Result:
## info:    FMU "S" carries a DAE formulation (fmi-ls-dae 1.0.0-alpha.1): 6 residuals over 0 states and 6 algebraic variables
## info:    FMU "S" is an acausal component (org.openmodelica.fmi-ls-dae-acausal 0.1.0): 2 terminal(s), 2 connector residual(s), 4 stream residual(s)
## info:    FMU "K" carries a DAE formulation (fmi-ls-dae 1.0.0-alpha.1): 6 residuals over 0 states and 6 algebraic variables
## info:    FMU "K" is an acausal component (org.openmodelica.fmi-ls-dae-acausal 0.1.0): 2 terminal(s), 2 connector residual(s), 4 stream residual(s)
## info:    FMU "V1" carries a DAE formulation (fmi-ls-dae 1.0.0-alpha.1): 9 residuals over 1 states and 8 algebraic variables
## info:    FMU "V1" is an acausal component (org.openmodelica.fmi-ls-dae-acausal 0.1.0): 3 terminal(s), 2 connector residual(s), 4 stream residual(s)
## info:    FMU "V2" carries a DAE formulation (fmi-ls-dae 1.0.0-alpha.1): 9 residuals over 1 states and 8 algebraic variables
## info:    FMU "V2" is an acausal component (org.openmodelica.fmi-ls-dae-acausal 0.1.0): 3 terminal(s), 2 connector residual(s), 4 stream residual(s)
## info:    FMU "O1" carries a DAE formulation (fmi-ls-dae 1.0.0-alpha.1): 1 residuals over 1 states and 0 algebraic variables
## info:    FMU "O1" is an acausal component (org.openmodelica.fmi-ls-dae-acausal 0.1.0): 1 terminal(s), 0 connector residual(s)
## info:    FMU "O2" carries a DAE formulation (fmi-ls-dae 1.0.0-alpha.1): 1 residuals over 1 states and 0 algebraic variables
## info:    FMU "O2" is an acausal component (org.openmodelica.fmi-ls-dae-acausal 0.1.0): 1 terminal(s), 0 connector residual(s)
## info:    system "model.root": 16 acausal connection(s) in 16 connection set(s) replace 8 connector residual(s) and 16 stream residual(s)
## info:    system "model.root" contains a component in DAE mode (fmi-ls-dae); integrating with IDA instead of cvode
## info:    system "model.root": DAE Jacobian 32x32, 236 structural nonzeros, 9 colour(s) — sparse (KLU), one residual evaluation per colour instead of one per unknown
## info:    Result file: DaeMode6_res.mat (bufferSize=10)
## info: V1.bal.p = 1.51791
## info: V2.bal.p = 1.31674
## info: V1.a.m_flow = 0.48209
## info: V2.a.m_flow = 0.68326
## info: V1.u = 0.50000
## info: V2.u = 2.00000
## info: V1.hA = 3.00000
## info: V2.XiA = 0.25000
## info:    Final Statistics for 'model.root':
##          NumSteps = 1024 NumResEvals  = 1099 NumLinSolvSetups = 26
##          NumNonlinSolvIters = 1097 NumNonlinSolvConvFails = 0 NumErrTestFails = 3
## endResult
