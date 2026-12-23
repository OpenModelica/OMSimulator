/*
 * This file is part of OpenModelica.
 *
 * Copyright (c) 1998-2026, Open Source Modelica Consortium (OSMC),
 * c/o Linköpings universitet, Department of Computer and Information Science,
 * SE-58183 Linköping, Sweden.
 *
 * All rights reserved.
 *
 * THIS PROGRAM IS PROVIDED UNDER THE TERMS OF AGPL VERSION 3 LICENSE OR
 * THIS OSMC PUBLIC LICENSE (OSMC-PL) VERSION 1.8.
 * ANY USE, REPRODUCTION OR DISTRIBUTION OF THIS PROGRAM CONSTITUTES
 * RECIPIENT'S ACCEPTANCE OF THE OSMC PUBLIC LICENSE OR THE GNU AGPL
 * VERSION 3, ACCORDING TO RECIPIENTS CHOICE.
 *
 * The OpenModelica software and the OSMC (Open Source Modelica Consortium)
 * Public License (OSMC-PL) are obtained from OSMC, either from the above
 * address, from the URLs:
 * http://www.openmodelica.org or
 * https://github.com/OpenModelica/ or
 * http://www.ida.liu.se/projects/OpenModelica,
 * and in the OpenModelica distribution.
 *
 * GNU AGPL version 3 is obtained from:
 * https://www.gnu.org/licenses/licenses.html#GPL
 *
 * This program is distributed WITHOUT ANY WARRANTY; without
 * even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE, EXCEPT AS EXPRESSLY SET FORTH
 * IN THE BY RECIPIENT SELECTED SUBSIDIARY LICENSE CONDITIONS OF OSMC-PL.
 *
 * See the full OSMC Public License conditions for more details.
 *
 */

#include "SystemSC.h"

#include "Component.h"
#include "ComponentFMUME.h"
#include "ComponentFMU3ME.h"
#include "ComponentTable.h"
#include "Flags.h"
#include "Model.h"
#include "ssd/Tags.h"

#include <algorithm>
#include <functional>
#include <cmath>
#include <set>
#include <map>
#include <cstring>
#include <sstream>
#include <iostream>

namespace
{
  /// The output grid is accumulated in floating-point arithmetic, so a grid
  /// point can end up a few ulp (Unit in the Last Place) away from an exact
  /// event time. Both would be written to the result file, leaving a redundant
  /// data point right next to the event, so let the event time win whenever the
  /// two are that close.
  void snapToEventTime(fmi2Real& endTime, fmi2Real eventTime)
  {
    if (fabs(endTime - eventTime) <= 1e-12 * (1.0 + fabs(endTime)))
      endTime = eventTime;
  }
}

int oms::cvode_rhs(sunrealtype t, N_Vector y, N_Vector ydot, void* user_data)
{
  SystemSC* system = (SystemSC*)user_data;
  oms_status_enu_t status;

  // set time and states in all FMUs for this residual evaluation
  for (size_t i=0, j_y=0; i < system->fmus.size(); ++i)
  {
    system->fmus[i]->setTime(t);

    if (0 == system->nStates[i])
      continue;

    for (size_t k = 0; k < system->nStates[i]; k++, j_y++)
      system->states[i][k] = NV_Ith_S(y, j_y);

    // set states
    status = system->fmus[i]->setContinuousStates(system->states[i]);
    if (oms_status_ok != status) return status;
  }

  // Propagate connected outputs into inputs (e.g. algebraic feedthrough across
  // FMU boundaries) so that the derivatives below see coupling inputs that are
  // consistent with the current state guess, instead of the value left over
  // from the last accepted step. Without this, tightly-coupled FMUs (e.g. two
  // FMUs closing an algebraic loop through connected signals) only get their
  // coupling updated once per accepted step, which is an explicit one-step-
  // delayed (Jacobi-style) coupling hidden inside what should be a fully
  // implicit combined ODE solve, and can destabilize the integration.
  status = system->updateInputs(system->simulationGraph);
  if (oms_status_ok != status) return status;

  // get state derivatives
  for (size_t i=0, j_ydot=0; i < system->fmus.size(); ++i)
  {
    if (0 == system->nStates[i])
      continue;

    status = system->fmus[i]->getDerivatives(system->states_der[i]);
    if (oms_status_ok != status) return status;

    for (size_t k=0; k < system->nStates[i]; ++k, ++j_ydot)
      NV_Ith_S(ydot, j_ydot) = system->states_der[i][k];
  }

  return 0;
}

int oms::cvode_rhs_algebraic(sunrealtype t, N_Vector y, N_Vector ydot, void* user_data)
{
  SystemSC* system = (SystemSC*)user_data;

  for (size_t i=0; i < system->fmus.size(); ++i)
    system->fmus[i]->setTime(t);

  NV_Ith_S(ydot, 0) = 0.0;

  return 0;
}

int oms::cvode_roots(sunrealtype t, N_Vector y, sunrealtype *gout, void *user_data)
{
  logDebug("cvode_roots at time " + std::to_string(t));
  SystemSC* system = (SystemSC*)user_data;
  oms_status_enu_t status;

  for (size_t i=0, j_y=0, j_gout=0; i < system->fmus.size(); ++i)
  {
    system->fmus[i]->setTime(t);

    if (0 != system->nStates[i])
    {
      for (size_t k = 0; k < system->nStates[i]; k++, j_y++)
        system->states[i][k] = NV_Ith_S(y, j_y);

      // set states
      status = system->fmus[i]->setContinuousStates(system->states[i]);
      if (oms_status_ok != status) return status;
    }

    status  = system->fmus[i]->getEventindicators(system->event_indicators[i], system->nEventIndicators[i]);
    if (oms_status_ok != status) return status;

    for (size_t k=0; k < system->nEventIndicators[i]; k++, j_gout++)
      gout[j_gout] = system->event_indicators[i][k];
  }

  return 0;
}

/* ---------------------------------------------------------------------------
 * fmi-ls-dae: the system as one implicit DAE
 *
 * The unknowns are laid out per component, [x_i | z_i], and so are the rows: a
 * component in DAE mode contributes the residuals it declares, an ODE component
 * the explicit rows x'_i - f_i(x, u, t). Both blocks are square, so the system
 * is, and a system may mix the two.
 *
 * The coupling is where it was for CVODE: updateInputs() propagates connected
 * outputs into inputs before the rows are evaluated, so the residuals see a
 * consistent coupling rather than the value left over from the last accepted
 * step.
 * ------------------------------------------------------------------------- */

/**
 * \brief Which algebraic loops of the simulation graph become rows of the
 *        global system, and what their unknowns are.
 *
 * Every connection of a loop contributes one unknown, the value of the input it
 * drives, and one row, output - input = 0 — the same system the inner Newton
 * solved, handed to IDA instead. A loop is only lifted if all of its
 * connections carry reals: an integer or boolean connection is not something a
 * continuous unknown can stand for, so such a loop keeps its inner solver.
 */
std::vector<bool> oms::SystemSC::allLoopsOf(DirectedGraph& graph) const
{
  size_t loops = 0;
  for (const scc_t& scc : graph.getSortedConnections())
    if (scc.thisIsALoop)
      ++loops;
  return std::vector<bool>(loops, true);
}

bool oms::SystemSC::anyComponentInDaeMode()
{
  for (const auto& component : getComponents())
  {
    const ComponentFMU3ME* fmu3 = dynamic_cast<const ComponentFMU3ME*>(component.second);
    if (fmu3 && fmu3->isInDaeMode())
      return true;
  }
  return false;
}

void oms::SystemSC::collectLiftedLoops()
{
  liftedConnections.clear();
  liftedLoops.clear();

  const std::vector<scc_t>& sortedConnections = simulationGraph.getSortedConnections();
  for (const scc_t& scc : sortedConnections)
  {
    if (!scc.thisIsALoop)
      continue;

    bool allReal = true;
    for (const auto& connection : scc.connections)
      if (simulationGraph.getNodes()[connection.second].getType() != oms_signal_type_real ||
          simulationGraph.getNodes()[connection.first].getType() != oms_signal_type_real)
        allReal = false;

    liftedLoops.push_back(allReal);
    if (!allReal)
    {
      logInfo("system \"" + std::string(getFullCref()) + "\": an algebraic loop over connections that are not all real keeps its own solver");
      continue;
    }

    for (const auto& connection : scc.connections)
      liftedConnections.push_back({connection.first, connection.second});
  }

  if (!liftedConnections.empty())
    logInfo("system \"" + std::string(getFullCref()) + "\": " + std::to_string(liftedConnections.size()) +
            " connection(s) of " + std::to_string(std::count(liftedLoops.begin(), liftedLoops.end(), true)) +
            " algebraic loop(s) are rows of the DAE system, not an inner solve");
}

/**
 * \brief Does this component own the graph node, i.e. is the node one of its
 *        own variables?
 */
static bool componentOwnsNode(const oms::Component* component, const oms::ComRef& node, std::string& variableName)
{
  // The connection graph of a system names its nodes relative to that system
  // ("A.u"), while a component knows itself by its full path
  // ("model.root.A"). Try both, so this does not depend on which one a caller
  // built the graph with.
  const std::string name = std::string(node);
  for (const std::string& prefix : {std::string(component->getFullCref()) + ".",
                                    std::string(component->getCref()) + "."})
  {
    if (name.rfind(prefix, 0) == 0 && name.size() > prefix.size())
    {
      variableName = name.substr(prefix.size());
      return true;
    }
  }
  return false;
}

oms_status_enu_t oms::SystemSC::collectAcausalConnections()
{
  acausalRows.clear();
  streamRows.clear();

  // The members of the terminals of the components, by the name a connection
  // of this system gives them ("R.p.v").
  struct Member
  {
    size_t component;
    fmi3ValueReference vr;
    bool flow;
    double sign;              ///< +1 for an inflow, -1 for an outflow, which the flow sum negates
    int column;               ///< its column if it is an unknown, else -1
    int residualRow;          ///< for a flow or a stream, the row of the residual that stands for it, else -1
    std::string terminal;     ///< "R.p", to find the rows of its terminal
    bool stream = false;      ///< a stream variable, connected by its outStream variable
    fmi3ValueReference inStreamVr = 0;  ///< for a stream, the variable that stands for its inStream
    int inStreamColumn = -1;  ///< and its column if it is an unknown
  };
  std::map<std::string, Member> members;
  std::map<std::string, std::vector<int>> rowsOfTerminal;
  std::map<std::string, std::vector<std::string>> flowsOfTerminal;

  bool anyAcausalComponent = false;
  for (size_t i = 0, j = 0; i < fmus.size(); ++i)
  {
    const size_t base = j;
    j += nStates[i] + nAlgebraic[i];

    ComponentFMU3ME* fmu3 = dynamic_cast<ComponentFMU3ME*>(fmus[i]);
    if (!fmu3 || !fmu3->isAcausalComponent())
      continue;
    anyAcausalComponent = true;
    const std::string prefix = std::string(fmus[i]->getCref()) + ".";

    // The unknowns of the component a member may be.
    std::map<fmi3ValueReference, int> columnOf;
    if (daeFmus[i])
    {
      const std::vector<fmi3ValueReference>& stateVrs = daeFmus[i]->getStateValueReferences();
      for (size_t k = 0; k < stateVrs.size() && k < nStates[i]; ++k)
        columnOf[stateVrs[k]] = static_cast<int>(base + k);
      const std::vector<uint32_t>& algVrs = daeFmus[i]->getLsDae().getAlgebraicVariables();
      for (size_t k = 0; k < algVrs.size(); ++k)
        columnOf[algVrs[k]] = static_cast<int>(base + nStates[i] + k);
    }

    // The row of each residual, and which of them stand for a flow.
    std::map<uint32_t, int> rowOfResidual;
    const std::vector<uint32_t>& residualVrs = fmu3->getLsDae().getResiduals();
    for (size_t k = 0; k < residualVrs.size(); ++k)
      rowOfResidual[residualVrs[k]] = static_cast<int>(base + k);
    std::map<std::string, int> rowOfFlow;
    for (const LsDaeAcausalManifest::ConnectorResidual& r : fmu3->getLsDaeAcausal().getConnectorResiduals())
    {
      const auto it = rowOfResidual.find(r.valueReference);
      if (it == rowOfResidual.end())
        return logError("system \"" + std::string(getFullCref()) + "\": the acausal manifest of \"" + std::string(fmus[i]->getFullCref()) +
                        "\" names residual " + std::to_string(r.valueReference) + " for \"" + r.variableName + "\", which is not one of its fmi-ls-dae residuals");
      rowOfFlow[r.variableName] = it->second;
      rowsOfTerminal[prefix + r.terminal].push_back(it->second);
    }
    std::map<std::string, int> rowOfStream;
    for (const LsDaeAcausalManifest::ConnectorResidual& r : fmu3->getLsDaeAcausal().getStreamResiduals())
    {
      const auto it = rowOfResidual.find(r.valueReference);
      if (it == rowOfResidual.end())
        return logError("system \"" + std::string(getFullCref()) + "\": the acausal manifest of \"" + std::string(fmus[i]->getFullCref()) +
                        "\" names residual " + std::to_string(r.valueReference) + " for inStream of \"" + r.variableName + "\", which is not one of its fmi-ls-dae residuals");
      rowOfStream[r.variableName] = it->second;
      rowsOfTerminal[prefix + r.terminal].push_back(it->second);
    }

    for (const Terminals::Terminal& terminal : fmu3->getTerminals().getTerminals())
    {
      for (const Terminals::Member& m : terminal.members)
      {
        const Variable* v = fmu3->getVariable(ComRef(fmu3->getTerminals().resolveAlias(m.variableName)));
        if (!v)
          continue;
        const fmi3ValueReference vr = v->getValueReferenceFMI3();
        const auto column = columnOf.find(vr);
        const auto row = rowOfFlow.find(m.variableName);
        members[prefix + m.variableName] = {i, vr, m.isFlow(), m.variableKind == "outflow" ? -1.0 : 1.0,
                                            column == columnOf.end() ? -1 : column->second,
                                            row == rowOfFlow.end() ? -1 : row->second,
                                            prefix + terminal.name};
        if (m.isFlow())
          flowsOfTerminal[prefix + terminal.name].push_back(prefix + m.variableName);
      }
      for (const Terminals::StreamMember& m : terminal.streamMembers)
      {
        const Variable* out = fmu3->getVariable(ComRef(fmu3->getTerminals().resolveAlias(m.outStreamVariableName)));
        const Variable* in = fmu3->getVariable(ComRef(fmu3->getTerminals().resolveAlias(m.inStreamVariableName)));
        if (!out || !in)
          continue;
        const fmi3ValueReference vr = out->getValueReferenceFMI3();
        const fmi3ValueReference inVr = in->getValueReferenceFMI3();
        const auto column = columnOf.find(vr);
        const auto inColumn = columnOf.find(inVr);
        const auto row = rowOfStream.find(m.outStreamVariableName);
        Member member = {i, vr, false, 1.0, column == columnOf.end() ? -1 : column->second,
                         row == rowOfStream.end() ? -1 : row->second, prefix + terminal.name};
        member.stream = true;
        member.inStreamVr = inVr;
        member.inStreamColumn = inColumn == columnOf.end() ? -1 : inColumn->second;
        members[prefix + m.outStreamVariableName] = member;
      }
    }
  }

  // The connection sets: the members joined by acausal connections.
  std::map<std::string, std::string> parent;
  std::function<std::string(const std::string&)> find = [&](const std::string& x) -> std::string {
    auto it = parent.find(x);
    if (it == parent.end() || it->second == x)
      return x;
    return it->second = find(it->second);
  };

  size_t nAcausalConnections = 0;
  for (const Connection* connection : getConnections())
  {
    if (!connection || connection->getType() != oms_connection_acausal)
      continue;
    ++nAcausalConnections;
    const std::string a = std::string(connection->getSignalA());
    const std::string b = std::string(connection->getSignalB());
    for (const std::string& name : {a, b})
    {
      const auto it = members.find(name);
      if (it == members.end())
        return logError("system \"" + std::string(getFullCref()) + "\": \"" + name + "\" is acausally connected but is not a terminal member of an acausal component");
      if (!daeFmus[it->second.component])
        return logError("system \"" + std::string(getFullCref()) + "\": \"" + name + "\" is acausally connected but its component does not run in DAE mode (fmi-ls-dae)");
      if (parent.find(name) == parent.end())
        parent[name] = name;
    }
    if (members[a].flow != members[b].flow)
      return logError("system \"" + std::string(getFullCref()) + "\": acausal connection between a flow and a potential: " + a + " -> " + b);
    if (members[a].stream != members[b].stream)
      return logError("system \"" + std::string(getFullCref()) + "\": acausal connection between a stream variable and a potential: " + a + " -> " + b);
    parent[find(a)] = find(b);
  }

  if (0 == nAcausalConnections)
  {
    if (anyAcausalComponent)
      logInfo("system \"" + std::string(getFullCref()) + "\": no acausal connections; the terminals of its acausal components stay unconnected (flow = 0)");
    return oms_status_ok;
  }

  std::map<std::string, std::vector<std::string>> sets;
  for (const auto& p : parent)
    sets[find(p.first)].push_back(p.first);

  // The rows the connected flows free, and the equations that take them.
  std::vector<int> freedRows;
  std::vector<AcausalRow> rows;
  auto termOf = [&](const Member& m, double factor) -> AcausalTerm {
    return {m.component, m.vr, factor, m.column, rowsOfTerminal[m.terminal]};
  };
  for (const auto& set : sets)
  {
    const std::vector<std::string>& names = set.second;
    const Member& first = members[names.front()];
    if (first.flow)
    {
      AcausalRow row{0, {}};
      for (const std::string& name : names)
      {
        const Member& m = members[name];
        if (m.residualRow < 0)
          return logError("system \"" + std::string(getFullCref()) + "\": the flow \"" + name + "\" is connected, but its component's acausal manifest names no residual for it");
        freedRows.push_back(m.residualRow);
        row.terms.push_back(termOf(m, m.sign));
      }
      rows.push_back(row);
    }
    else if (first.stream)
    {
      // Each stream variable gets the mixing rule of the others, in the row of
      // the residual that stood for its own inStream.
      for (const std::string& name : names)
      {
        const Member& m = members[name];
        if (m.residualRow < 0)
          return logError("system \"" + std::string(getFullCref()) + "\": the stream variable \"" + name + "\" is connected, but its component's acausal manifest names no residual for its inStream");
        StreamRow row{static_cast<size_t>(m.residualRow), {m.component, m.inStreamVr, 1.0, m.inStreamColumn, rowsOfTerminal[m.terminal]}, {}};
        for (const std::string& other : names)
        {
          if (other == name)
            continue;
          const Member& o = members[other];
          const std::vector<std::string>& flows = flowsOfTerminal[o.terminal];
          if (flows.size() != 1)
            return logError("system \"" + std::string(getFullCref()) + "\": the stream variable \"" + other + "\" is connected, but its terminal has " +
                            std::to_string(flows.size()) + " flow variables; the mixing rule needs exactly one");
          const Member& f = members[flows.front()];
          row.others.push_back({termOf(o, 1.0), termOf(f, f.sign)});
        }
        streamRows.push_back(row);
      }
    }
    else
    {
      for (size_t k = 1; k < names.size(); ++k)
        rows.push_back({0, {termOf(first, 1.0), termOf(members[names[k]], -1.0)}});
    }
  }

  if (rows.size() != freedRows.size())
    return logError("system \"" + std::string(getFullCref()) + "\": the acausal connections give " + std::to_string(rows.size()) +
                    " equation(s) for the " + std::to_string(freedRows.size()) + " residual(s) of the connected flows; "
                    "every connection set of a terminal needs as many potentials as flows");

  std::sort(freedRows.begin(), freedRows.end());
  for (size_t k = 0; k < rows.size(); ++k)
  {
    rows[k].row = static_cast<size_t>(freedRows[k]);
    acausalRows.push_back(rows[k]);
  }

  logInfo("system \"" + std::string(getFullCref()) + "\": " + std::to_string(nAcausalConnections) + " acausal connection(s) in " +
          std::to_string(sets.size()) + " connection set(s) replace " + std::to_string(freedRows.size()) + " connector residual(s)" +
          (streamRows.empty() ? std::string() : " and " + std::to_string(streamRows.size()) + " stream residual(s)"));
  return oms_status_ok;
}

void oms::SystemSC::buildDaeJacobianSparsity()
{
  daeJacRowsByColumn.clear();
  daeJacColorOfColumn.clear();
  daeJacColumnsOfColor.clear();
  daeJacIncrement.clear();
  daeJacSparse = false;

  const size_t n = nDaeUnknowns;
  if (0 == n)
    return;

  // Where each component's unknowns sit, and which column a value reference of
  // it stands for. A state and its derivative share a column: one difference
  // quotient carries dF/dx + cj*dF/dder(x) together.
  std::vector<size_t> columnOfComponent(fmus.size(), 0);
  std::vector<std::map<fmi3ValueReference, int>> columnOfValueReference(fmus.size());
  const size_t loopBase = n - liftedConnections.size();

  for (size_t i = 0, j = 0; i < fmus.size(); ++i)
  {
    columnOfComponent[i] = j;
    if (daeFmus[i])
    {
      const std::vector<fmi3ValueReference>& stateVrs = daeFmus[i]->getStateValueReferences();
      const std::vector<fmi3ValueReference>& derVrs = daeFmus[i]->getDerivativeValueReferences();
      if (stateVrs.size() != nStates[i])
      {
        // The component could not say which state each derivative belongs to;
        // without that a residual's dependency on a state cannot be placed.
        logInfo("system \"" + std::string(getFullCref()) + "\": the DAE Jacobian of \"" +
                std::string(fmus[i]->getFullCref()) + "\" has no usable structure; differencing it densely");
        return;
      }
      for (size_t k = 0; k < nStates[i]; ++k)
      {
        columnOfValueReference[i][stateVrs[k]] = static_cast<int>(j + k);
        columnOfValueReference[i][derVrs[k]] = static_cast<int>(j + k);
      }
      const std::vector<uint32_t>& algVrs = daeFmus[i]->getLsDae().getAlgebraicVariables();
      for (size_t k = 0; k < algVrs.size(); ++k)
        columnOfValueReference[i][algVrs[k]] = static_cast<int>(j + nStates[i] + k);
    }
    j += nStates[i] + nAlgebraic[i];
  }

  // A lifted loop's unknown is the value of an input of some component, so a
  // residual that depends on that input depends on that column.
  std::vector<int> componentOfLoop(liftedConnections.size(), -1);
  std::vector<int> componentOfLoopOutput(liftedConnections.size(), -1);
  for (size_t k = 0; k < liftedConnections.size(); ++k)
  {
    for (size_t i = 0; i < fmus.size(); ++i)
    {
      std::string variableName;
      if (componentOwnsNode(fmus[i], simulationGraph.getNodes()[liftedConnections[k].input].getName(), variableName))
      {
        componentOfLoop[k] = static_cast<int>(i);
        if (daeFmus[i])
        {
          const Variable* v = daeFmus[i]->getVariable(ComRef(variableName));
          if (v)
            columnOfValueReference[i][v->getValueReferenceFMI3()] = static_cast<int>(loopBase + k);
        }
      }
      if (componentOwnsNode(fmus[i], simulationGraph.getNodes()[liftedConnections[k].output].getName(), variableName))
        componentOfLoopOutput[k] = static_cast<int>(i);
    }
  }

  // The loop unknowns that drive a component. A residual of it may depend on any
  // of them, and the manifest does not say: the dependencies it declares are
  // those of the FMU's own DAE Jacobian, whose columns are the states and the
  // algebraic variables — an input is not one of them. It only becomes an
  // unknown here, where the master carries it, so these columns are added to
  // every row of the component whether the manifest names them or not.
  auto incomingLoopColumns = [&](size_t i, std::vector<int>& out) {
    for (size_t k = 0; k < liftedConnections.size(); ++k)
      if (componentOfLoop[k] == static_cast<int>(i))
        out.push_back(static_cast<int>(loopBase + k));
  };

  // All the columns of one component, plus those: what a row is taken to reach
  // when nothing more precise is known.
  auto columnsAround = [&](size_t i, std::vector<int>& out) {
    for (size_t k = 0; k < nStates[i] + nAlgebraic[i]; ++k)
      out.push_back(static_cast<int>(columnOfComponent[i] + k));
    incomingLoopColumns(i, out);
  };

  std::vector<std::vector<int>> columnsByRow(n);
  size_t row = 0;
  for (size_t i = 0; i < fmus.size(); ++i)
  {
    if (daeFmus[i])
    {
      const std::vector<std::vector<uint32_t>>& dependencies = daeFmus[i]->getLsDae().getResidualDependencies();
      for (size_t k = 0; k < nStates[i] + nAlgebraic[i]; ++k, ++row)
      {
        bool exact = k < dependencies.size() && !dependencies[k].empty();
        if (exact)
        {
          for (const uint32_t vr : dependencies[k])
          {
            const auto it = columnOfValueReference[i].find(vr);
            if (it == columnOfValueReference[i].end())
            {
              // A value reference that is not one of the unknowns: a parameter or
              // time, which contribute nothing, or a variable of the component
              // that stands for the unknowns behind it. Cannot tell the two
              // apart here, so take the whole component.
              exact = false;
              break;
            }
            columnsByRow[row].push_back(it->second);
          }
        }
        if (exact)
          incomingLoopColumns(i, columnsByRow[row]);
        else
        {
          columnsByRow[row].clear();
          columnsAround(i, columnsByRow[row]);
        }
      }
    }
    else
    {
      // x' - f(x, u, t): its own states, and whatever drives its inputs.
      for (size_t k = 0; k < nStates[i]; ++k, ++row)
        columnsAround(i, columnsByRow[row]);
    }
  }

  // A loop row is output - input: the unknown it stands for, and whatever the
  // component computing that output depends on.
  for (size_t k = 0; k < liftedConnections.size(); ++k, ++row)
  {
    columnsByRow[row].push_back(static_cast<int>(loopBase + k));
    if (componentOfLoopOutput[k] >= 0)
      columnsAround(static_cast<size_t>(componentOfLoopOutput[k]), columnsByRow[row]);
    else
      for (size_t c = 0; c < n; ++c)
        columnsByRow[row].push_back(static_cast<int>(c));
  }

  // An acausal connection row reaches the members it sums: each one's own
  // column if it is an unknown, and whatever the residuals of its terminal
  // reached — those take the flow and the potentials as arguments, so their
  // dependencies cover what a member that is computed by the component (an
  // alias, a constant) depends on.
  // A stream row reaches the same for its inStream variable and for the stream
  // and flow variables of the other members.
  if (!acausalRows.empty() || !streamRows.empty())
  {
    const std::vector<std::vector<int>> componentColumnsByRow = columnsByRow;
    auto addColumns = [&](const AcausalTerm& term, std::vector<int>& columns) {
      if (term.column >= 0)
        columns.push_back(term.column);
      if (term.terminalRows.empty())
        columnsAround(term.component, columns);
      for (const int r : term.terminalRows)
        columns.insert(columns.end(), componentColumnsByRow[r].begin(), componentColumnsByRow[r].end());
    };
    for (const AcausalRow& acausal : acausalRows)
    {
      std::vector<int>& columns = columnsByRow[acausal.row];
      columns.clear();
      for (const AcausalTerm& term : acausal.terms)
        addColumns(term, columns);
    }
    for (const StreamRow& stream : streamRows)
    {
      std::vector<int>& columns = columnsByRow[stream.row];
      columns.clear();
      addColumns(stream.inStream, columns);
      for (const StreamTerm& other : stream.others)
      {
        addColumns(other.stream, columns);
        addColumns(other.flow, columns);
      }
    }
  }

  // Transpose, and drop the duplicates a conservative row may have collected.
  daeJacRowsByColumn.assign(n, {});
  size_t nnz = 0;
  for (size_t r = 0; r < n; ++r)
  {
    std::sort(columnsByRow[r].begin(), columnsByRow[r].end());
    columnsByRow[r].erase(std::unique(columnsByRow[r].begin(), columnsByRow[r].end()), columnsByRow[r].end());
    for (const int c : columnsByRow[r])
      daeJacRowsByColumn[c].push_back(static_cast<int>(r));
    nnz += columnsByRow[r].size();
  }

  // Greedy distance-1 colouring of the columns: two columns may share a colour
  // only when no row reaches both, which is what makes their contributions
  // separable in a single differenced evaluation.
  daeJacColorOfColumn.assign(n, -1);
  for (size_t c = 0; c < n; ++c)
  {
    std::set<int> forbidden;
    for (const int r : daeJacRowsByColumn[c])
      for (const int other : columnsByRow[r])
        if (other != static_cast<int>(c) && daeJacColorOfColumn[other] >= 0)
          forbidden.insert(daeJacColorOfColumn[other]);

    int color = 0;
    while (forbidden.count(color))
      ++color;
    daeJacColorOfColumn[c] = color;
    if (static_cast<size_t>(color) >= daeJacColumnsOfColor.size())
      daeJacColumnsOfColor.resize(color + 1);
    daeJacColumnsOfColor[color].push_back(static_cast<int>(c));
  }

  daeJacIncrement.assign(n, 0.0);
  logInfo("system \"" + std::string(getFullCref()) + "\": DAE Jacobian " + std::to_string(n) + "x" + std::to_string(n) +
          ", " + std::to_string(nnz) + " structural nonzeros, " + std::to_string(daeJacColumnsOfColor.size()) +
          " colour(s) — sparse (KLU), one residual evaluation per colour instead of one per unknown");
}

/**
 * \brief The DAE Jacobian dF/dy + cj*dF/dy', differenced one colour at a time.
 *
 * The colouring makes every column of a colour distinguishable in a single
 * evaluation, because no row reaches two of them, so the whole matrix costs as
 * many residual evaluations as there are colours. IDA's own difference quotient
 * would cost one per unknown, and each of those calls into every FMU of the
 * system.
 */
int oms::ida_jac(sunrealtype t, sunrealtype cj, N_Vector yy, N_Vector yp, N_Vector rr,
                 SUNMatrix Jac, void* user_data, N_Vector tmp1, N_Vector tmp2, N_Vector tmp3)
{
  SystemSC* system = (SystemSC*)user_data;
  const size_t n = system->nDaeUnknowns;

  // A sparse matrix carries its structure in the same arrays as its values, and
  // SUNMatZero would wipe it; every entry of the pattern is written below
  // anyway, structure and value together.
  sunindextype* colptrs = nullptr;
  sunindextype* rowvals = nullptr;
  sunrealtype* data = nullptr;
  if (system->daeJacSparse)
  {
    colptrs = SUNSparseMatrix_IndexPointers(Jac);
    rowvals = SUNSparseMatrix_IndexValues(Jac);
    data = SUNSparseMatrix_Data(Jac);
    sunindextype at = 0;
    for (size_t j = 0; j < n; ++j)
    {
      colptrs[j] = at;
      at += static_cast<sunindextype>(system->daeJacRowsByColumn[j].size());
    }
    colptrs[n] = at;
  }
  else
    SUNMatZero(Jac);

  sunrealtype hh = 0.0;
  if (IDAGetCurrentStep(system->solverData.ida.mem, &hh) != IDA_SUCCESS)
    return -1;
  // Its own vector: tmp3 takes the perturbed residual below, which would
  // otherwise overwrite the weights before the next colour reads them.
  if (IDAGetErrWeights(system->solverData.ida.mem, system->solverData.ida.ewt) != IDA_SUCCESS)
    return -1;

  const sunrealtype srur = std::sqrt(SUN_UNIT_ROUNDOFF);

  for (const std::vector<int>& columns : system->daeJacColumnsOfColor)
  {
    N_VScale(1.0, yy, tmp1);
    N_VScale(1.0, yp, tmp2);

    for (const int j : columns)
    {
      const sunrealtype yj = NV_Ith_S(yy, j);
      const sunrealtype ypj = NV_Ith_S(yp, j);
      const sunrealtype ewtj = NV_Ith_S(system->solverData.ida.ewt, j);

      // IDA's own difference quotient increment (IDADenseDQJac).
      sunrealtype inc = std::max(srur * std::max(std::fabs(yj), std::fabs(hh * ypj)), 1.0 / ewtj);
      if (hh * ypj < 0.0)
        inc = -inc;
      inc = (yj + inc) - yj;
      if (0.0 == inc)
        inc = srur;

      system->daeJacIncrement[j] = inc;
      NV_Ith_S(tmp1, j) = yj + inc;
      NV_Ith_S(tmp2, j) = ypj + cj * inc;
    }

    if (0 != ida_res(t, tmp1, tmp2, tmp3, user_data))
      return -1;

    for (const int j : columns)
    {
      const sunrealtype scale = 1.0 / system->daeJacIncrement[j];
      const std::vector<int>& rows = system->daeJacRowsByColumn[j];
      for (size_t k = 0; k < rows.size(); ++k)
      {
        const int i = rows[k];
        const sunrealtype value = (NV_Ith_S(tmp3, i) - NV_Ith_S(rr, i)) * scale;
        if (system->daeJacSparse)
        {
          const sunindextype at = colptrs[j] + static_cast<sunindextype>(k);
          rowvals[at] = i;
          data[at] = value;
        }
        else
          SM_ELEMENT_D(Jac, i, j) = value;
      }
    }
  }

  // The point the components hold is the perturbed one; put the original back so
  // whatever reads them next does not see it.
  if (oms_status_ok != system->setDaePoint(t, yy, yp))
    return -1;

  return 0;
}

oms_status_enu_t oms::SystemSC::setDaePoint(double t, N_Vector yy, N_Vector yp)
{
  oms_status_enu_t status;

  for (size_t i = 0, j = 0; i < fmus.size(); ++i)
  {
    fmus[i]->setTime(t);

    const size_t xoff = j;   // where this component's states sit in y and yp
    for (size_t k = 0; k < nStates[i]; ++k, ++j)
      states[i][k] = NV_Ith_S(yy, j);
    for (size_t k = 0; k < nAlgebraic[i]; ++k, ++j)
      algebraicVars[i][k] = NV_Ith_S(yy, j);

    if (nStates[i] > 0)
    {
      status = fmus[i]->setContinuousStates(states[i]);
      if (oms_status_ok != status) return status;
    }

    if (daeFmus[i])
    {
      // The implicit form's residuals are a function of (t, x, x', z), so the
      // derivatives are knowns the master hands over, not something the FMU owes.
      if (nStates[i] > 0)
      {
        for (size_t k = 0; k < nStates[i]; ++k)
          states_der[i][k] = NV_Ith_S(yp, xoff + k);
        status = daeFmus[i]->setDerivatives(states_der[i]);
        if (oms_status_ok != status) return status;
      }
      if (nAlgebraic[i] > 0)
      {
        status = daeFmus[i]->setAlgebraicVariables(algebraicVars[i]);
        if (oms_status_ok != status) return status;
      }
    }
  }

  // The loop connections IDA owns: the unknown is the value of the driven input.
  // Set before the propagation below, which then leaves those loops alone.
  for (size_t k = 0; k < liftedConnections.size(); ++k)
  {
    const double value = NV_Ith_S(yy, nDaeUnknowns - liftedConnections.size() + k);
    if (oms_status_ok != setReal(simulationGraph.getNodes()[liftedConnections[k].input].getName(), value))
      return oms_status_error;
  }

  // The rest of the coupling, before the rows below are asked for.
  return updateInputsInternal(simulationGraph, &liftedLoops);
}

oms_status_enu_t oms::SystemSC::getDaePoint(N_Vector yy, N_Vector yp)
{
  oms_status_enu_t status;

  for (size_t i = 0, j = 0; i < fmus.size(); ++i)
  {
    if (nStates[i] > 0)
    {
      status = fmus[i]->getContinuousStates(states[i]);
      if (oms_status_ok != status) return status;
      status = fmus[i]->getDerivatives(states_der[i]);
      if (oms_status_ok != status) return status;
    }
    if (daeFmus[i] && nAlgebraic[i] > 0)
    {
      status = daeFmus[i]->getAlgebraicVariables(algebraicVars[i]);
      if (oms_status_ok != status) return status;
    }

    for (size_t k = 0; k < nStates[i]; ++k, ++j)
    {
      NV_Ith_S(yy, j) = states[i][k];
      NV_Ith_S(yp, j) = states_der[i][k];
    }
    for (size_t k = 0; k < nAlgebraic[i]; ++k, ++j)
    {
      NV_Ith_S(yy, j) = algebraicVars[i][k];
      NV_Ith_S(yp, j) = 0.0;   // an algebraic unknown has no derivative row
    }
  }

  // The lifted loop connections, seeded with the values the inputs hold — after
  // initialization, or after an event, that is the best guess there is.
  for (size_t k = 0, j = nDaeUnknowns - liftedConnections.size(); k < liftedConnections.size(); ++k, ++j)
  {
    double value = 0.0;
    if (oms_status_ok != getReal(simulationGraph.getNodes()[liftedConnections[k].input].getName(), value))
      return oms_status_error;
    NV_Ith_S(yy, j) = value;
    NV_Ith_S(yp, j) = 0.0;
  }

  return oms_status_ok;
}

int oms::ida_res(sunrealtype t, N_Vector yy, N_Vector yp, N_Vector rr, void* user_data)
{
  SystemSC* system = (SystemSC*)user_data;

  if (oms_status_ok != system->setDaePoint(t, yy, yp))
    return -1;

  for (size_t i = 0, j = 0; i < system->fmus.size(); ++i)
  {
    if (system->daeFmus[i])
    {
      const size_t n = system->nStates[i] + system->nAlgebraic[i];
      if (n == 0)
        continue;
      if (oms_status_ok != system->daeFmus[i]->getDaeResiduals(system->residuals[i]))
        return -1;
      for (size_t k = 0; k < n; ++k, ++j)
        NV_Ith_S(rr, j) = system->residuals[i][k];
    }
    else
    {
      // An ODE component closes its own rows: x' - f(x, u, t).
      if (0 == system->nStates[i])
        continue;
      if (oms_status_ok != system->fmus[i]->getDerivatives(system->states_der[i]))
        return -1;
      for (size_t k = 0; k < system->nStates[i]; ++k, ++j)
        NV_Ith_S(rr, j) = NV_Ith_S(yp, j) - system->states_der[i][k];
    }
  }

  // The lifted loop rows: what the driving output now says, against the value
  // IDA is carrying for the input it drives.
  for (size_t k = 0, j = system->nDaeUnknowns - system->liftedConnections.size();
       k < system->liftedConnections.size(); ++k, ++j)
  {
    double value = 0.0;
    if (oms_status_ok != system->getReal(system->simulationGraph.getNodes()[system->liftedConnections[k].output].getName(), value))
      return -1;
    NV_Ith_S(rr, j) = value - NV_Ith_S(yy, j);
  }

  // The acausal connection rows, in place of the residuals of the connected
  // flows: what the terminal members now hold, summed.
  for (const SystemSC::AcausalRow& acausal : system->acausalRows)
  {
    double sum = 0.0;
    for (const SystemSC::AcausalTerm& term : acausal.terms)
    {
      double value = 0.0;
      if (oms_status_ok != system->daeFmus[term.component]->getFloat64({term.vr}, &value))
        return -1;
      sum += term.factor * value;
    }
    NV_Ith_S(rr, acausal.row) = sum;
  }

  // The stream rows, in place of the residuals of the connected streams'
  // inStream: the mixing rule of the other members of the set.
  for (const SystemSC::StreamRow& stream : system->streamRows)
  {
    double inStream = 0.0;
    if (oms_status_ok != system->daeFmus[stream.inStream.component]->getFloat64({stream.inStream.vr}, &inStream))
      return -1;
    double mixed = 0.0;
    if (stream.others.size() == 1)
    {
      if (oms_status_ok != system->daeFmus[stream.others[0].stream.component]->getFloat64({stream.others[0].stream.vr}, &mixed))
        return -1;
    }
    else
    {
      // The regularization of OpenModelica's flowThreshold, so that a set
      // without flow out of the others still has a mixing temperature.
      const double eps = 1e-7;
      double num = 0.0, den = 0.0;
      for (const SystemSC::StreamTerm& other : stream.others)
      {
        double h = 0.0, m = 0.0;
        if (oms_status_ok != system->daeFmus[other.stream.component]->getFloat64({other.stream.vr}, &h) ||
            oms_status_ok != system->daeFmus[other.flow.component]->getFloat64({other.flow.vr}, &m))
          return -1;
        const double w = std::max(-other.flow.factor * m, eps);
        num += w * h;
        den += w;
      }
      mixed = num / den;
    }
    NV_Ith_S(rr, stream.row) = inStream - mixed;
  }

  return 0;
}

int oms::ida_roots(sunrealtype t, N_Vector yy, N_Vector yp, sunrealtype *gout, void* user_data)
{
  SystemSC* system = (SystemSC*)user_data;

  if (oms_status_ok != system->setDaePoint(t, yy, yp))
    return -1;

  for (size_t i = 0, j_gout = 0; i < system->fmus.size(); ++i)
  {
    if (0 == system->nEventIndicators[i])
      continue;
    if (oms_status_ok != system->fmus[i]->getEventindicators(system->event_indicators[i], system->nEventIndicators[i]))
      return -1;
    for (size_t k = 0; k < system->nEventIndicators[i]; ++k, ++j_gout)
      gout[j_gout] = system->event_indicators[i][k];
  }

  return 0;
}

oms::SystemSC::SystemSC(const ComRef& cref, Model* parentModel, System* parentSystem)
  : oms::System(cref, oms_system_sc, parentModel, parentSystem, oms_solver_sc_cvode)
{
}

oms::SystemSC::~SystemSC()
{
}

oms::System* oms::SystemSC::NewSystem(const oms::ComRef& cref, oms::Model* parentModel, oms::System* parentSystem)
{
  if (!cref.isValidIdent())
  {
    logError_InvalidIdent(cref);
    return NULL;
  }

  if ((parentModel && parentSystem) || (!parentModel && !parentSystem))
  {
    logError_InternalError;
    return NULL;
  }

  System* system = new SystemSC(cref, parentModel, parentSystem);
  return system;
}

std::string oms::SystemSC::getSolverName() const
{
  switch (solverMethod)
  {
    case oms_solver_sc_explicit_euler:
      return std::string("euler");
    case oms_solver_sc_cvode:
      return std::string("cvode");
    case oms_solver_sc_ida:
      return std::string("ida");
    default:
      return std::string("unknown");
  }
}

oms_status_enu_t oms::SystemSC::setSolverMethod(std::string solver)
{
  if (std::string("euler") == solver)
    solverMethod = oms_solver_sc_explicit_euler;
  else if (std::string("cvode") == solver)
    solverMethod = oms_solver_sc_cvode;
  else if (std::string("ida") == solver)
    solverMethod = oms_solver_sc_ida;
  else
    return oms_status_error;

  return oms_status_ok;
}

oms_status_enu_t oms::SystemSC::exportToSSD_SimulationInformation(pugi::xml_node& node) const
{
  std::ostringstream ssAbsoluteTolerance, ssRelativeTolerance, ssMinimumStepSize, ssMaximumStepSize, ssInitialStepSize;
  ssRelativeTolerance << relativeTolerance;
  ssMinimumStepSize << minimumStepSize;
  ssMaximumStepSize << maximumStepSize;
  ssInitialStepSize << initialStepSize;

  /* ssd:SimulationInformation should be added as vendor specific annotations from Version 1.0 */
  pugi::xml_node node_simulation_information = node.append_child(oms::ssp::Version1_0::simulation_information);

  pugi::xml_node node_solver = node_simulation_information.append_child(oms::ssp::Version1_0::VariableStepSolver);
  node_solver.append_attribute("description") = getSolverName().c_str();
  node_solver.append_attribute("relativeTolerance") = ssRelativeTolerance.str().c_str();
  node_solver.append_attribute("minimumStepSize") = ssMinimumStepSize.str().c_str();
  node_solver.append_attribute("maximumStepSize") = ssMaximumStepSize.str().c_str();
  node_solver.append_attribute("initialStepSize") = ssInitialStepSize.str().c_str();

  return oms_status_ok;
}

oms_status_enu_t oms::SystemSC::importFromSSD_SimulationInformation(const pugi::xml_node& node, const std::string& sspVersion)
{
  std::string solverName = "";
  const char* VariableStepSolver = "";

  pugi::xml_node variableStepSolver = node.child(oms::ssp::Version1_0::VariableStepSolver);
  if (variableStepSolver)
  {
    solverName = variableStepSolver.attribute("description").as_string();
    VariableStepSolver = oms::ssp::Version1_0::VariableStepSolver;
  }
  else if (node.child("VariableStepSolver"))
  {
    solverName = node.child("VariableStepSolver").attribute("description").as_string();
    VariableStepSolver = "VariableStepSolver";
  }
  else // no solver settings from OMSimulator 3; keep the default solver
    return oms_status_ok;

  if (oms_status_ok != setSolverMethod(solverName))
    return oms_status_error;

  relativeTolerance = node.child(VariableStepSolver).attribute("relativeTolerance").as_double();
  minimumStepSize = node.child(VariableStepSolver).attribute("minimumStepSize").as_double();
  maximumStepSize = node.child(VariableStepSolver).attribute("maximumStepSize").as_double();
  initialStepSize = node.child(VariableStepSolver).attribute("initialStepSize").as_double();
  return oms_status_ok;
}

oms_status_enu_t oms::SystemSC::instantiate()
{
  // there shouldn't be any subsystem
  for (const auto& subsystem : getSubSystems())
    if (oms_status_ok != subsystem.second->instantiate())
      return oms_status_error;

  for (const auto& component : getComponents())
    if (oms_status_ok != component.second->instantiate())
      return oms_status_error;

  if (oms_solver_sc_explicit_euler == solverMethod)
    ;
  else if (oms_solver_sc_cvode == solverMethod)
    solverData.cvode.mem = nullptr;
  else if (oms_solver_sc_ida == solverMethod)
    solverData.ida.mem = nullptr;
  else
    return logError_InternalError;

  return oms_status_ok;
}

oms_status_enu_t oms::SystemSC::initialize()
{
  clock.reset();
  CallClock callClock(clock);

  if (oms_status_ok != updateDependencyGraphs())
    return oms_status_error;

  // fmi-ls-dae: a component in DAE mode does not solve for its own algebraic
  // outputs — the master does — so a loop through one cannot be closed by the
  // inner Newton here. Leave every loop of the initialization graph to the
  // consistent-initial-conditions solve at the end of this function.
  daeMode = anyComponentInDaeMode();
  if (daeMode)
  {
    std::vector<bool> allLoops = allLoopsOf(initializationGraph);
    if (oms_status_ok != updateInputsInternal(initializationGraph, &allLoops))
      return oms_status_error;
  }
  else if (oms_status_ok != updateInputs(initializationGraph))
    return oms_status_error;

  for (const auto& subsystem : getSubSystems())
    if (oms_status_ok != subsystem.second->initialize())
      return oms_status_error;

  size_t n_states = 0;
  for (const auto& component : getComponents())
  {
    if (oms_status_ok != component.second->initialize())
      return oms_status_error;

    Component * fmu = nullptr;
    if (component.second->getType() == oms_component_fmu)
      fmu = dynamic_cast<ComponentFMUME*>(component.second);
    else if (component.second->getType() == oms_component_fmu3)
      fmu = dynamic_cast<ComponentFMU3ME*>(component.second);

    if (!fmu)
      continue; // skip non-FMU components or failed casts

    fmus.push_back(fmu);

    nStates.push_back(fmus.back()->getNumberOfContinuousStates());
    n_states += nStates.back();
    nEventIndicators.push_back(fmus.back()->getNumberOfEventIndicators());

    states.push_back((double*)calloc(nStates.back(), sizeof(double)));
    states_der.push_back((double*)calloc(nStates.back(), sizeof(double)));
    states_nominal.push_back((double*)calloc(nStates.back(), sizeof(double)));
    event_indicators.push_back((double*)calloc(nEventIndicators.back(), sizeof(double)));
    event_indicators_prev.push_back((double*)calloc(nEventIndicators.back(), sizeof(double)));

    // fmi-ls-dae: a component that was switched into DAE mode carries algebraic
    // unknowns of its own and answers with residuals instead of derivatives.
    ComponentFMU3ME* fmu3 = dynamic_cast<ComponentFMU3ME*>(fmu);
    const bool inDaeMode = fmu3 && fmu3->isInDaeMode();
    daeFmus.push_back(inDaeMode ? fmu3 : nullptr);
    nAlgebraic.push_back(inDaeMode ? fmu3->getNumberOfAlgebraicVariables() : 0);
    algebraicVars.push_back((double*)calloc(nAlgebraic.back(), sizeof(double)));
    residuals.push_back((double*)calloc(inDaeMode ? fmu3->getNumberOfDaeResiduals() : 0, sizeof(double)));
    if (inDaeMode)
      daeMode = true;   // already true from anyComponentInDaeMode(), kept for clarity
    nDaeUnknowns += nStates.back() + nAlgebraic.back();
   }

  // fmi-ls-dae: with IDA driving the system, an algebraic loop over connections
  // can be rows of it instead of an inner Newton of its own.
  if (daeMode)
  {
    collectLiftedLoops();
    nDaeUnknowns += liftedConnections.size();
  }

  // Acausal connections are rows of the DAE system, so they need one; and
  // without them an acausal component simply keeps flow = 0 at its terminals.
  if (daeMode)
  {
    if (oms_status_ok != collectAcausalConnections())
      return oms_status_error;
  }
  else
  {
    for (const Connection* connection : getConnections())
      if (connection && connection->getType() == oms_connection_acausal)
        return logError("system "" + std::string(getFullCref()) + "": acausal connection " + std::string(connection->getSignalA()) + " -> " +
                        std::string(connection->getSignalB()) + " needs its components in DAE mode (fmi-ls-dae)");
  }

  if (daeMode && oms_solver_sc_ida != solverMethod)
  {
    // DAE mode is not a choice the user makes: a component that declares a DAE
    // formulation has no explicit ODE for CVODE to integrate.
    logInfo("system \"" + std::string(getFullCref()) + "\" contains a component in DAE mode (fmi-ls-dae); integrating with IDA instead of " + getSolverName());
    solverMethod = oms_solver_sc_ida;
  }
  else if (!daeMode && oms_solver_sc_ida == solverMethod)
  {
    logInfo("system \"" + std::string(getFullCref()) + "\" contains no component in DAE mode; integrating with CVODE instead of ida");
    solverMethod = oms_solver_sc_cvode;
  }

  // Now that fmus is filled, the per-FMU flags the integrator steps write to
  // can be sized. make_unique value-initializes them, i.e. all false.
  callEventUpdate = std::make_unique<bool[]>(fmus.size());
  terminateSimulation = std::make_unique<bool[]>(fmus.size());

  singleSteps = false;
  for (const Component* fmu : fmus)
  {
    const FMUInfo* info = fmu->getFMUInfo();
    if (!info || !info->getCompletedIntegratorStepNotNeeded())
      singleSteps = true;
  }

  if (n_states == 0)
    logInfo("model doesn't contain any continuous state");

  oms_status_enu_t status;
  size_t n_event_indicators = 0;
  for (size_t i=0; i<fmus.size(); ++i)
  {
    // get states and state derivatives
    if (fmus[i]->getNumberOfContinuousStates() > 0)
    {
      status = fmus[i]->getContinuousStates(states[i]);
      if (oms_status_ok != status) return status;
      status = fmus[i]->getDerivatives(states_der[i]);
      if (oms_status_ok != status) return status;
      status = fmus[i]->getNominalsOfContinuousStates(states_nominal[i]);
      if (oms_status_ok != status) return status;

      // Check if nominals are greater 0
      bool illegalNominals = false;
      for(size_t l=0; l<nStates[i]; l++)
      {
        if (states_nominal[i][l] <= 0)
        {
          if (Flags::ZeroNominal())
          {
            if (!illegalNominals)
              logWarning(std::string(fmus[i]->getFullCref()) + ": Illegal nominal value will be replaced with 1.0 because the flag --zeroNominal is used");
            illegalNominals = true;
            states_nominal[i][l] = 1.0;
          }
          else
            return logError(std::string(fmus[i]->getFullCref()) + ": Illegal nominal value provided by the FMU.");
        }
      }
    }
    n_event_indicators += nEventIndicators[i];
    if (fmus[i]->getNumberOfEventIndicators() > 0)
    {
      status = fmus[i]->getEventindicators(event_indicators[i]);
      if (oms_status_ok != status) return status;
    }
  }

  if (oms_solver_sc_cvode == solverMethod)
  {
    size_t n_states = 0;
    for (size_t i=0; i < fmus.size(); ++i)
      n_states += nStates[i];

    algebraic = n_states == 0;
    if (algebraic)
      n_states = 1;

    /* Create the SUNDIALS context every other SUNDIALS object is created with */
    if (SUNContext_Create(SUN_COMM_NULL, &solverData.cvode.sunctx) != SUN_SUCCESS)
      logError("SUNDIALS_ERROR: SUNContext_Create() failed");

    /* Mute SUNDIALS' own output, use OMSimulator's logger */
    {
      SUNLogger logger = NULL;
      if (SUNContext_GetLogger(solverData.cvode.sunctx, &logger) == SUN_SUCCESS && logger != NULL)
      {
        SUNLogger_SetErrorFilename(logger, "");
        SUNLogger_SetWarningFilename(logger, "");
        SUNLogger_SetInfoFilename(logger, "");
        SUNLogger_SetDebugFilename(logger, "");
      }
    }

    solverData.cvode.y = N_VNew_Serial(static_cast<long>(n_states), solverData.cvode.sunctx);
    if (!solverData.cvode.y) logError("SUNDIALS_ERROR: N_VNew_Serial() failed - returned NULL pointer");

    if (algebraic)
      NV_Ith_S(solverData.cvode.y, 0) = 0.0;
    else
      for (size_t j=0, k=0; j < fmus.size(); ++j)
        for (size_t i=0; i < nStates[j]; ++i, ++k)
          NV_Ith_S(solverData.cvode.y, k) = states[j][i];
    //N_VPrint_Serial(solverData.cvode.y);

    solverData.cvode.abstol = N_VNew_Serial(static_cast<long>(n_states), solverData.cvode.sunctx);
    if (!solverData.cvode.abstol) logError("SUNDIALS_ERROR: N_VNew_Serial() failed - returned NULL pointer");

    if (algebraic)
      NV_Ith_S(solverData.cvode.abstol, 0) = relativeTolerance;
    else
      for (size_t j=0, k=0; j < fmus.size(); ++j)
        for (size_t i=0; i < nStates[j]; ++i, ++k)
          NV_Ith_S(solverData.cvode.abstol, k) = relativeTolerance*states_nominal[j][i];
    //N_VPrint_Serial(solverData.cvode.abstol);

    // Call CVodeCreate to create the solver memory and specify the
    // Backward Differentiation Formula and the use of a Newton iteration
    solverData.cvode.mem = CVodeCreate(CV_BDF, solverData.cvode.sunctx);
    if (!solverData.cvode.mem) logError("SUNDIALS_ERROR: CVodeCreate() failed - returned NULL pointer");

    int flag = CVodeSetUserData(solverData.cvode.mem, (void*)this);
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeSetUserData() failed with flag = " + std::to_string(flag));

    // Call CVodeInit to initialize the integrator memory and specify the
    // user's right hand side function in y'=cvode_rhs(t,y), the inital time T0, and
    // the initial dependent variable vector y.
    flag = CVodeInit(solverData.cvode.mem, algebraic ? cvode_rhs_algebraic : cvode_rhs, time, solverData.cvode.y);
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeInit() failed with flag = " + std::to_string(flag));

    flag = CVodeRootInit(solverData.cvode.mem, n_event_indicators, cvode_roots);
    if (flag != CV_SUCCESS) logError("SUNDIALS_ERROR: CVodeRootInit() failed with flag = " + std::to_string(flag));

    // Call CVodeSVtolerances to specify the scalar relative tolerance
    // and vector absolute tolerances
    flag = CVodeSVtolerances(solverData.cvode.mem, relativeTolerance, solverData.cvode.abstol);
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeSVtolerances() failed with flag = " + std::to_string(flag));

    // Call N_VNew_Serial and SUNDenseMatrix to generate dense vector abd natrix for lin. solver module
    solverData.cvode.liny = N_VNew_Serial(n_states, solverData.cvode.sunctx);
    if (solverData.cvode.liny == NULL) logError("SUNDIALS_ERROR: N_VNew_Serial() failed");
    solverData.cvode.J = SUNDenseMatrix(n_states, n_states, solverData.cvode.sunctx);
    if (solverData.cvode.J == NULL) logError("SUNDIALS_ERROR: SUNDenseMatrix() failed");

    // Call SUNLinSol_Dense to creat linear solver object
    solverData.cvode.linSol = SUNLinSol_Dense(solverData.cvode.liny, solverData.cvode.J, solverData.cvode.sunctx);
    if (solverData.cvode.linSol == NULL) logError("SUNDIALS_ERROR: SUNLinSol_Dense() failed");

    // Call CVodeSetLinearSolver to set the dense linear solver */
    flag = CVodeSetLinearSolver(solverData.cvode.mem, solverData.cvode.linSol, solverData.cvode.J);
    if (flag < 0) logError("SUNDIALS_ERROR: CVDense() failed with flag = " + std::to_string(flag));

    logInfo("maximum step size for '" + std::string(getFullCref()) + "': " + std::to_string(maximumStepSize));
    flag = CVodeSetMaxStep(solverData.cvode.mem, maximumStepSize);
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeSetMaxStep() failed with flag = " + std::to_string(flag));

    // further settings from cpp runtime
    flag = CVodeSetInitStep(solverData.cvode.mem, initialStepSize);                      // INITIAL STEPSIZE
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeSetInitStep() failed with flag = " + std::to_string(flag));
    flag = CVodeSetMaxOrd(solverData.cvode.mem, 5);                                      // MAXIMUM ORDER
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeSetMaxOrd() failed with flag = " + std::to_string(flag));
    flag = CVodeSetMaxConvFails(solverData.cvode.mem, Flags::CVODEMaxNLSFailures());     // MAXIMUM NUMBER OF NONLINEAR CONVERGENCE FAILURES
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeSetMaxConvFails() failed with flag = " + std::to_string(flag));
    flag = CVodeSetStabLimDet(solverData.cvode.mem, true);                               // STABILITY DETECTION
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeSetStabLimDet() failed with flag = " + std::to_string(flag));
    flag = CVodeSetMinStep(solverData.cvode.mem, minimumStepSize);                       // MINIMUM STEPSIZE
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeSetMinStep() failed with flag = " + std::to_string(flag));
    flag = CVodeSetMaxNonlinIters(solverData.cvode.mem, Flags::CVODEMaxNLSIterations()); // MAXIMUM NUMBER OF ITERATIONS
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeSetMaxNonlinIters() failed with flag = " + std::to_string(flag));
    flag = CVodeSetMaxErrTestFails(solverData.cvode.mem, Flags::CVODEMaxErrTestFails()); // MAXIMUM NUMBER OF ERROR TEST FAILURES
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeSetMaxErrTestFails() failed with flag = " + std::to_string(flag));
    flag = CVodeSetMaxNumSteps(solverData.cvode.mem, Flags::CVODEMaxSteps());            // MAXIMUM NUMBER OF STEPS
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeSetMaxNumSteps() failed with flag = " + std::to_string(flag));
  }
  else if (oms_solver_sc_ida == solverMethod)
  {
    // fmi-ls-dae: one implicit system over [states | algebraic variables].
    if (SUNContext_Create(SUN_COMM_NULL, &solverData.ida.sunctx) != SUN_SUCCESS)
      logError("SUNDIALS_ERROR: SUNContext_Create() failed");

    /* Mute SUNDIALS' own output, use OMSimulator's logger */
    {
      SUNLogger logger = NULL;
      if (SUNContext_GetLogger(solverData.ida.sunctx, &logger) == SUN_SUCCESS && logger != NULL)
      {
        SUNLogger_SetErrorFilename(logger, "");
        SUNLogger_SetWarningFilename(logger, "");
        SUNLogger_SetInfoFilename(logger, "");
        SUNLogger_SetDebugFilename(logger, "");
      }
    }

    const long n = static_cast<long>(nDaeUnknowns);
    solverData.ida.y = N_VNew_Serial(n, solverData.ida.sunctx);
    solverData.ida.yp = N_VNew_Serial(n, solverData.ida.sunctx);
    solverData.ida.id = N_VNew_Serial(n, solverData.ida.sunctx);
    solverData.ida.abstol = N_VNew_Serial(n, solverData.ida.sunctx);
    solverData.ida.ewt = N_VNew_Serial(n, solverData.ida.sunctx);
    if (!solverData.ida.y || !solverData.ida.yp || !solverData.ida.id || !solverData.ida.abstol || !solverData.ida.ewt)
      return logError("SUNDIALS_ERROR: N_VNew_Serial() failed - returned NULL pointer");

    // The point the components hold after their own initialization, and which
    // of the unknowns are differential: IDACalcIC solves for the algebraic ones
    // and for the derivatives of the differential ones.
    if (oms_status_ok != getDaePoint(solverData.ida.y, solverData.ida.yp))
      return oms_status_error;

    for (size_t i = 0, j = 0; i < fmus.size(); ++i)
    {
      for (size_t k = 0; k < nStates[i]; ++k, ++j)
      {
        NV_Ith_S(solverData.ida.id, j) = 1.0;
        NV_Ith_S(solverData.ida.abstol, j) = relativeTolerance * states_nominal[i][k];
      }
      for (size_t k = 0; k < nAlgebraic[i]; ++k, ++j)
      {
        NV_Ith_S(solverData.ida.id, j) = 0.0;
        // The FMU gives no nominal for an algebraic unknown of its own, so the
        // relative tolerance stands in for it.
        NV_Ith_S(solverData.ida.abstol, j) = relativeTolerance;
      }
    }

    for (size_t k = 0, j = nDaeUnknowns - liftedConnections.size(); k < liftedConnections.size(); ++k, ++j)
    {
      NV_Ith_S(solverData.ida.id, j) = 0.0;
      NV_Ith_S(solverData.ida.abstol, j) = relativeTolerance;
    }

    solverData.ida.mem = IDACreate(solverData.ida.sunctx);
    if (!solverData.ida.mem) return logError("SUNDIALS_ERROR: IDACreate() failed - returned NULL pointer");

    int flag = IDASetUserData(solverData.ida.mem, (void*)this);
    if (flag < 0) return logError("SUNDIALS_ERROR: IDASetUserData() failed with flag = " + std::to_string(flag));

    flag = IDAInit(solverData.ida.mem, ida_res, time, solverData.ida.y, solverData.ida.yp);
    if (flag < 0) return logError("SUNDIALS_ERROR: IDAInit() failed with flag = " + std::to_string(flag));

    flag = IDASVtolerances(solverData.ida.mem, relativeTolerance, solverData.ida.abstol);
    if (flag < 0) return logError("SUNDIALS_ERROR: IDASVtolerances() failed with flag = " + std::to_string(flag));

    flag = IDASetId(solverData.ida.mem, solverData.ida.id);
    if (flag < 0) return logError("SUNDIALS_ERROR: IDASetId() failed with flag = " + std::to_string(flag));

    solverData.ida.suppressAlg = false;

    if (n_event_indicators > 0)
    {
      flag = IDARootInit(solverData.ida.mem, static_cast<int>(n_event_indicators), ida_roots);
      if (flag < 0) return logError("SUNDIALS_ERROR: IDARootInit() failed with flag = " + std::to_string(flag));
    }

    // The components' manifests say which unknowns each residual reaches. That
    // structure does two things: it colours the columns, so the Jacobian is
    // differenced a colour at a time instead of a column at a time — a handful
    // of residual evaluations instead of one per unknown, each of which calls
    // into every FMU — and it lets the matrix be held sparse and factorized by
    // KLU. Without a usable structure the matrix is dense and IDA differences it
    // itself.
    buildDaeJacobianSparsity();
    daeJacSparse = !daeJacColumnsOfColor.empty();

    if (daeJacSparse)
    {
      sunindextype nnz = 0;
      for (const std::vector<int>& rows : daeJacRowsByColumn)
        nnz += static_cast<sunindextype>(rows.size());

      solverData.ida.J = SUNSparseMatrix(n, n, nnz, CSC_MAT, solverData.ida.sunctx);
      if (!solverData.ida.J) return logError("SUNDIALS_ERROR: SUNSparseMatrix() failed");
      solverData.ida.linSol = SUNLinSol_KLU(solverData.ida.y, solverData.ida.J, solverData.ida.sunctx);
      if (!solverData.ida.linSol) return logError("SUNDIALS_ERROR: SUNLinSol_KLU() failed");
    }
    else
    {
      solverData.ida.J = SUNDenseMatrix(n, n, solverData.ida.sunctx);
      if (!solverData.ida.J) return logError("SUNDIALS_ERROR: SUNDenseMatrix() failed");
      solverData.ida.linSol = SUNLinSol_Dense(solverData.ida.y, solverData.ida.J, solverData.ida.sunctx);
      if (!solverData.ida.linSol) return logError("SUNDIALS_ERROR: SUNLinSol_Dense() failed");
    }

    flag = IDASetLinearSolver(solverData.ida.mem, solverData.ida.linSol, solverData.ida.J);
    if (flag < 0) return logError("SUNDIALS_ERROR: IDASetLinearSolver() failed with flag = " + std::to_string(flag));

    if (daeJacSparse)
    {
      flag = IDASetJacFn(solverData.ida.mem, ida_jac);
      if (flag < 0) return logError("SUNDIALS_ERROR: IDASetJacFn() failed with flag = " + std::to_string(flag));
    }

    flag = IDASetMaxStep(solverData.ida.mem, maximumStepSize);
    if (flag < 0) return logError("SUNDIALS_ERROR: IDASetMaxStep() failed with flag = " + std::to_string(flag));
    if (initialStepSize > 0.0)
    {
      flag = IDASetInitStep(solverData.ida.mem, initialStepSize);
      if (flag < 0) return logError("SUNDIALS_ERROR: IDASetInitStep() failed with flag = " + std::to_string(flag));
    }
    flag = IDASetMaxNumSteps(solverData.ida.mem, Flags::CVODEMaxSteps());
    if (flag < 0) return logError("SUNDIALS_ERROR: IDASetMaxNumSteps() failed with flag = " + std::to_string(flag));

    // The start point the components initialized to need not satisfy the
    // coupled system; IDA solves for a consistent one before the first step.
    if (oms_status_ok != calcConsistentInitialConditions(time + maximumStepSize))
      return oms_status_error;
  }

  // Mark algebraic loops to be updated on next call
  forceLoopsToBeUpdated();

  return oms_status_ok;
}

oms_status_enu_t oms::SystemSC::terminate()
{
  // an error must not stop the termination of the others
  oms_status_enu_t status = oms_status_ok;

  for (const auto& subsystem : getSubSystems())
    if (oms_status_ok != subsystem.second->terminate())
      status = oms_status_error;

  for (const auto& component : getComponents())
    if (oms_status_ok != component.second->terminate())
      status = oms_status_error;

  if (oms_solver_sc_ida == solverMethod && solverData.ida.mem)
  {
    long int nst = 0, nre = 0, nsetups = 0, nni = 0, ncfn = 0, netf = 0;
    IDAGetNumSteps(solverData.ida.mem, &nst);
    IDAGetNumResEvals(solverData.ida.mem, &nre);
    IDAGetNumLinSolvSetups(solverData.ida.mem, &nsetups);
    IDAGetNumErrTestFails(solverData.ida.mem, &netf);
    IDAGetNumNonlinSolvIters(solverData.ida.mem, &nni);
    IDAGetNumNonlinSolvConvFails(solverData.ida.mem, &ncfn);

    std::string msg = "Final Statistics for '" + std::string(getFullCref()) + "':\n";
    msg += "NumSteps = " + std::to_string(nst) + " NumResEvals  = " + std::to_string(nre) + " NumLinSolvSetups = " + std::to_string(nsetups) + "\n";
    msg += "NumNonlinSolvIters = " + std::to_string(nni) + " NumNonlinSolvConvFails = " + std::to_string(ncfn) + " NumErrTestFails = " + std::to_string(netf);
    logInfo(msg);

    SUNMatDestroy(solverData.ida.J);
    SUNLinSolFree(solverData.ida.linSol);
    N_VDestroy_Serial(solverData.ida.y);
    N_VDestroy_Serial(solverData.ida.yp);
    N_VDestroy_Serial(solverData.ida.id);
    N_VDestroy_Serial(solverData.ida.abstol);
    N_VDestroy_Serial(solverData.ida.ewt);
    IDAFree(&(solverData.ida.mem));
    SUNContext_Free(&(solverData.ida.sunctx));
    solverData.ida.mem = nullptr;
  }

  if (oms_solver_sc_cvode == solverMethod && solverData.cvode.mem)
  {
    long int nst, nfe, nsetups, nni, ncfn, netf;
    int flag;

    flag = CVodeGetNumSteps(solverData.cvode.mem, &nst);
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeGetNumSteps() failed with flag = " + std::to_string(flag));
    flag = CVodeGetNumRhsEvals(solverData.cvode.mem, &nfe);
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeGetNumRhsEvals() failed with flag = " + std::to_string(flag));
    flag = CVodeGetNumLinSolvSetups(solverData.cvode.mem, &nsetups);
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeGetNumLinSolvSetups() failed with flag = " + std::to_string(flag));
    flag = CVodeGetNumErrTestFails(solverData.cvode.mem, &netf);
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeGetNumErrTestFails() failed with flag = " + std::to_string(flag));
    flag = CVodeGetNumNonlinSolvIters(solverData.cvode.mem, &nni);
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeGetNumNonlinSolvIters() failed with flag = " + std::to_string(flag));
    flag = CVodeGetNumNonlinSolvConvFails(solverData.cvode.mem, &ncfn);
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeGetNumNonlinSolvConvFails() failed with flag = " + std::to_string(flag));

    std::string msg = "Final Statistics for '" + std::string(getFullCref()) + "':\n";
    msg += "NumSteps = " + std::to_string(nst) + " NumRhsEvals  = " + std::to_string(nfe) + " NumLinSolvSetups = " + std::to_string(nsetups) + "\n";
    msg += "NumNonlinSolvIters = " + std::to_string(nni) + " NumNonlinSolvConvFails = " + std::to_string(ncfn) + " NumErrTestFails = " + std::to_string(netf);
    logInfo(msg);

    SUNMatDestroy(solverData.cvode.J);
    N_VDestroy_Serial(solverData.cvode.liny);
    SUNLinSolFree(solverData.cvode.linSol);
    N_VDestroy_Serial(solverData.cvode.y);
    N_VDestroy_Serial(solverData.cvode.abstol);
    CVodeFree(&(solverData.cvode.mem));
    SUNContext_Free(&(solverData.cvode.sunctx));
    solverData.cvode.mem = NULL;
  }

  for (size_t i=0; i<fmus.size(); ++i)
  {
    free(states[i]);
    free(states_der[i]);
    free(states_nominal[i]);
    free(event_indicators[i]);
    free(event_indicators_prev[i]);
    free(algebraicVars[i]);
    free(residuals[i]);
  }

  fmus.clear();
  daeFmus.clear();
  callEventUpdate.reset();
  terminateSimulation.reset();
  nStates.clear();
  nEventIndicators.clear();
  nAlgebraic.clear();
  algebraicVars.clear();
  residuals.clear();
  daeMode = false;
  nDaeUnknowns = 0;
  liftedConnections.clear();
  acausalRows.clear();
  streamRows.clear();
  liftedLoops.clear();
  daeJacRowsByColumn.clear();
  daeJacColorOfColumn.clear();
  daeJacColumnsOfColor.clear();
  daeJacIncrement.clear();
  daeJacSparse = false;
  states.clear();
  states_der.clear();
  states_nominal.clear();
  event_indicators.clear();
  event_indicators_prev.clear();

  return status;
}

oms_status_enu_t oms::SystemSC::reset()
{
  clearInputValues();

  for (const auto& subsystem : getSubSystems())
    if (oms_status_ok != subsystem.second->reset())
      return oms_status_error;

  for (const auto& component : getComponents())
    if (oms_status_ok != component.second->reset())
      return oms_status_error;

  if (oms_solver_sc_ida == solverMethod && solverData.ida.mem)
  {
    long int nst = 0, nre = 0, nsetups = 0, nni = 0, ncfn = 0, netf = 0;
    IDAGetNumSteps(solverData.ida.mem, &nst);
    IDAGetNumResEvals(solverData.ida.mem, &nre);
    IDAGetNumLinSolvSetups(solverData.ida.mem, &nsetups);
    IDAGetNumErrTestFails(solverData.ida.mem, &netf);
    IDAGetNumNonlinSolvIters(solverData.ida.mem, &nni);
    IDAGetNumNonlinSolvConvFails(solverData.ida.mem, &ncfn);

    std::string msg = "Final Statistics for '" + std::string(getFullCref()) + "':\n";
    msg += "NumSteps = " + std::to_string(nst) + " NumResEvals  = " + std::to_string(nre) + " NumLinSolvSetups = " + std::to_string(nsetups) + "\n";
    msg += "NumNonlinSolvIters = " + std::to_string(nni) + " NumNonlinSolvConvFails = " + std::to_string(ncfn) + " NumErrTestFails = " + std::to_string(netf);
    logInfo(msg);

    SUNMatDestroy(solverData.ida.J);
    SUNLinSolFree(solverData.ida.linSol);
    N_VDestroy_Serial(solverData.ida.y);
    N_VDestroy_Serial(solverData.ida.yp);
    N_VDestroy_Serial(solverData.ida.id);
    N_VDestroy_Serial(solverData.ida.abstol);
    N_VDestroy_Serial(solverData.ida.ewt);
    IDAFree(&(solverData.ida.mem));
    SUNContext_Free(&(solverData.ida.sunctx));
    solverData.ida.mem = nullptr;
  }

  if (oms_solver_sc_cvode == solverMethod && solverData.cvode.mem)
  {
    long int nst, nfe, nsetups, nni, ncfn, netf;
    int flag;

    flag = CVodeGetNumSteps(solverData.cvode.mem, &nst);
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeGetNumSteps() failed with flag = " + std::to_string(flag));
    flag = CVodeGetNumRhsEvals(solverData.cvode.mem, &nfe);
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeGetNumRhsEvals() failed with flag = " + std::to_string(flag));
    flag = CVodeGetNumLinSolvSetups(solverData.cvode.mem, &nsetups);
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeGetNumLinSolvSetups() failed with flag = " + std::to_string(flag));
    flag = CVodeGetNumErrTestFails(solverData.cvode.mem, &netf);
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeGetNumErrTestFails() failed with flag = " + std::to_string(flag));
    flag = CVodeGetNumNonlinSolvIters(solverData.cvode.mem, &nni);
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeGetNumNonlinSolvIters() failed with flag = " + std::to_string(flag));
    flag = CVodeGetNumNonlinSolvConvFails(solverData.cvode.mem, &ncfn);
    if (flag < 0) logError("SUNDIALS_ERROR: CVodeGetNumNonlinSolvConvFails() failed with flag = " + std::to_string(flag));

    std::string msg = "Final Statistics for '" + std::string(getFullCref()) + "':\n";
    msg += "NumSteps = " + std::to_string(nst) + " NumRhsEvals  = " + std::to_string(nfe) + " NumLinSolvSetups = " + std::to_string(nsetups) + "\n";
    msg += "NumNonlinSolvIters = " + std::to_string(nni) + " NumNonlinSolvConvFails = " + std::to_string(ncfn) + " NumErrTestFails = " + std::to_string(netf);
    logInfo(msg);

    SUNMatDestroy(solverData.cvode.J);
    N_VDestroy_Serial(solverData.cvode.liny);
    SUNLinSolFree(solverData.cvode.linSol);
    N_VDestroy_Serial(solverData.cvode.y);
    N_VDestroy_Serial(solverData.cvode.abstol);
    CVodeFree(&(solverData.cvode.mem));
    SUNContext_Free(&(solverData.cvode.sunctx));
    solverData.cvode.mem = nullptr;
  }

  // Free arrays allocated by initialize() and clear the per-FMU tracking
  // vectors it populated, so a subsequent initialize() call starts fresh
  // instead of appending duplicate entries for every FMU (which corrupts
  // solver setup and causes lifecycle calls like enterContinuousTimeMode()
  // to be issued twice for the same FMU).
  for (double* ptr : algebraicVars) free(ptr);
  for (double* ptr : residuals) free(ptr);
  for (double* ptr : states) free(ptr);
  for (double* ptr : states_der) free(ptr);
  for (double* ptr : states_nominal) free(ptr);
  for (double* ptr : event_indicators) free(ptr);
  for (double* ptr : event_indicators_prev) free(ptr);
  fmus.clear();
  daeFmus.clear();
  callEventUpdate.reset();
  terminateSimulation.reset();
  nStates.clear();
  nEventIndicators.clear();
  nAlgebraic.clear();
  algebraicVars.clear();
  residuals.clear();
  daeMode = false;
  nDaeUnknowns = 0;
  liftedConnections.clear();
  acausalRows.clear();
  streamRows.clear();
  liftedLoops.clear();
  daeJacRowsByColumn.clear();
  daeJacColorOfColumn.clear();
  daeJacColumnsOfColor.clear();
  daeJacIncrement.clear();
  daeJacSparse = false;
  states.clear();
  states_der.clear();
  states_nominal.clear();
  event_indicators.clear();
  event_indicators_prev.clear();

  return oms_status_ok;
}

oms_status_enu_t oms::SystemSC::handleDeferredInputs()
{
  if (inStep || !getModel().validState(oms_modelState_simulation))
    return oms_status_ok;

  return handleEventForDeferredInputs();
}

oms_status_enu_t oms::SystemSC::handleEventForDeferredInputs()
{
  bool deferred = false;
  for (const auto& fmu : fmus)
    deferred = deferred || fmu->hasDeferredInputs();
  if (!deferred)
    return oms_status_ok;

  logDebug("event for deferred discrete inputs at " + std::to_string(time));
  oms_status_enu_t status;

  for (const auto& component : getComponents())
    component.second->setTime(time);

  for (size_t i = 0; i < fmus.size(); ++i)
  {
    status = fmus[i]->enterEventMode();
    if (oms_status_ok != status) return status;
  }

  for (size_t i = 0; i < fmus.size(); ++i)
  {
    status = fmus[i]->applyDeferredInputs();
    if (oms_status_ok != status) return status;

    status = fmus[i]->doEventIteration();
    if (oms_status_ok != status) return status;
  }

  if (oms_solver_sc_ida == solverMethod)
  {
    std::vector<bool> allLoops = allLoopsOf(eventGraph);
    status = updateInputsInternal(eventGraph, &allLoops);
  }
  else
    status = updateInputs(eventGraph);
  if (oms_status_ok != status) return status;

  for (size_t i = 0; i < fmus.size(); ++i)
  {
    status = fmus[i]->enterContinuousTimeMode();
    if (oms_status_ok != status) return status;

    if (0 == nStates[i])
      continue;

    status = fmus[i]->getContinuousStates(states[i]);
    if (oms_status_ok != status) return status;
  }

  int flag;
  switch (solverMethod)
  {
    case oms_solver_sc_cvode:
      for (size_t j=0, k=0; j < fmus.size(); ++j)
        for (size_t i=0; i < nStates[j]; ++i, ++k)
          NV_Ith_S(solverData.cvode.y, k) = states[j][i];

      flag = CVodeReInit(solverData.cvode.mem, time, solverData.cvode.y);
      if (flag < 0) return logError("SUNDIALS_ERROR: CVodeReInit() failed with flag = " + std::to_string(flag));
      break;

    case oms_solver_sc_ida:
      status = getDaePoint(solverData.ida.y, solverData.ida.yp);
      if (oms_status_ok != status) return status;

      flag = IDAReInit(solverData.ida.mem, time, solverData.ida.y, solverData.ida.yp);
      if (flag < 0) return logError("SUNDIALS_ERROR: IDAReInit() failed with flag = " + std::to_string(flag));

      return calcConsistentInitialConditions(std::min(time + maximumStepSize, getModel().getStopTime()));

    default:
      break;
  }

  return oms_status_ok;
}

oms_status_enu_t oms::SystemSC::doStep()
{
  oms_status_enu_t status = handleEventForDeferredInputs();
  if (oms_status_ok != status)
    return status;

  inStep = true;
  switch(solverMethod)
  {
    case oms_solver_sc_explicit_euler:
      status = doStepEuler();
      break;

    case oms_solver_sc_cvode:
      status = doStepCVODE();
      break;

    case oms_solver_sc_ida:
      status = doStepIDA();
      break;

    default:
      status = logError_InternalError;
  }
  inStep = false;
  return status;
}

oms_status_enu_t oms::SystemSC::doStepEuler()
{
  oms_status_enu_t status;

  // Step 1: Initialize state variables and time
  fmi2Real end_time = std::min(time + maximumStepSize, getModel().getStopTime());
  const fmi2Real event_time_tolerance = 1e-4;

  logDebug("doStepEuler: " + std::to_string(time) + " -> " + std::to_string(end_time));

  // Step 2: Backup states for potential rollback
  std::vector<double *> states_backup;
  std::vector<double *> states_der_backup;

  for (size_t i = 0; i < fmus.size(); ++i)
  {
    if (nStates[i] > 0)
    {
      states_backup.push_back((double*)calloc(nStates[i], sizeof(double)));
      states_der_backup.push_back((double*)calloc(nStates[i], sizeof(double)));
    }
    else
    {
      states_backup.push_back(nullptr);
      states_der_backup.push_back(nullptr);
    }
  }
  for (size_t i = 0; i < fmus.size(); ++i)
  {
    if (nStates[i] > 0)
    {
      status = fmus[i]->getContinuousStates(states_backup[i]);
      if (oms_status_ok != status) return status;
      status = fmus[i]->getDerivatives(states_der_backup[i]);
      if (oms_status_ok != status) return status;
    }
    status = fmus[i]->getEventindicators(event_indicators_prev[i], nEventIndicators[i]);
    if (oms_status_ok != status) return status;
  }

  fmi2Real step_size_adjustment = maximumStepSize;
  bool event_detected = false;

  fmi2Real tnext = end_time + 1.0;
  bool terminated = false;
  for (size_t i = 0; i < fmus.size(); ++i)
  {
    if (fmus[i]->getNextEventTimeDefined() && (tnext > fmus[i]->getNextEventTime()) && (time < fmus[i]->getNextEventTime()))
      tnext = fmus[i]->getNextEventTime();

    if(fmus[i]->getTerminateSimulation())
    {
      logInfo("Simulation terminated by FMU " + std::string(fmus[i]->getFullCref()) + " at time " + std::to_string(time));
      getModel().setStopTime(time);
      terminated = true;
    }
  }
  snapToEventTime(end_time, tnext);

  fmi2Real event_time = end_time;

  // Step 3: Main integration loop
  while (time < end_time && !terminated)
  {
    if(tnext < event_time)
      event_time = tnext;

    step_size_adjustment *= 0.5; // reduce the step size in each iteration

    // a. Evaluate derivatives for each FMU
    const fmi2Real step_size = event_time - time;  // Substep size, do one step from current time to the event
    logDebug("step_size: " + std::to_string(step_size) + " | " + std::to_string(time) + " -> " + std::to_string(event_time));
    for (size_t i = 0; i < fmus.size(); ++i)
    {
      if (0 == nStates[i])
        continue;

      for (size_t k = 0; k < nStates[i]; ++k)
        states[i][k] = states_backup[i][k] + step_size * states_der_backup[i][k];

      status = fmus[i]->setContinuousStates(states[i]);
      if (oms_status_ok != status) return status;
    }

    // b. Event Detection
    event_detected = event_time == tnext;
    logDebug("Event detected: " + std::to_string(event_detected));
    for (size_t i = 0; i < fmus.size() && !event_detected; ++i)
    {
      status = fmus[i]->getEventindicators(event_indicators[i], nEventIndicators[i]);
      if (oms_status_ok != status) return status;

      for (size_t k=0; k < nEventIndicators[i]; k++)
      {
        if ((event_indicators[i][k] > 0) != (event_indicators_prev[i][k] > 0))
        {
          logDebug("event detected");
          event_detected = true;
          break;
        }
      }
    }

    // c. Event handling and step advancement
    if (!event_detected)
    {
      logDebug("no event detected");

      if (event_time == end_time)
      {
        // Integrate normally to the end time if no events are ahead
        time = event_time;
        step_size_adjustment = maximumStepSize;

        // set time
        for (const auto& component : getComponents())
          component.second->setTime(time);

        for (size_t i = 0; i < fmus.size(); ++i)
        {
          status = fmus[i]->completedIntegratorStep(true, callEventUpdate[i], terminateSimulation[i]);
          if (oms_status_ok != status) return status;
        }

        // emit the left limit of the event (if it hasn't already been emitted)
        updateInputs(simulationGraph); //pass the continuousTimeMode dependency graph which involves only connections of type Real
        if (isTopLevelSystem())
          getModel().emit(time, false);

        logDebug("integrate normally to the end time if no events are ahead");
      }
      else
      {
        // Advance to the tentative event time and check again
        event_time += step_size_adjustment;
        logDebug("advance to the tentative event time and check again");
      }
    }
    else
    {
      if (event_time == tnext || step_size_adjustment < event_time_tolerance)
      {
        logDebug("event found!!! " + std::to_string(event_time));

        // Event detected: Restore to last "safe" state and integrate directly to event time
        time = event_time;
        step_size_adjustment = maximumStepSize;
        event_time = end_time;

        // emit the left limit of the event (if it hasn't already been emitted)
        if (isTopLevelSystem())
          getModel().emit(time, false);

        // set time
        for (const auto& component : getComponents())
          component.second->setTime(time);

        // Enter event mode and handle discrete state updates for each FMU
        for (size_t i = 0; i < fmus.size(); ++i)
        {
          status = fmus[i]->completedIntegratorStep(true, callEventUpdate[i], terminateSimulation[i]);
          if (oms_status_ok != status) return status;

          status = fmus[i]->enterEventMode();
          if (oms_status_ok != status) return status;

          fmus[i]->doEventIteration();

          status = fmus[i]->enterContinuousTimeMode();
          if (oms_status_ok != status) return status;

          if (nStates[i] > 0)
          {
            status = fmus[i]->getContinuousStates(states_backup[i]);
            if (oms_status_ok != status) return status;
            status = fmus[i]->getDerivatives(states_der_backup[i]);
            if (oms_status_ok != status) return status;
          }

          status = fmus[i]->getEventindicators(event_indicators_prev[i]);
          if (oms_status_ok != status) return status;
        }

        // find next time event
        tnext = end_time + 1.234;
        for (size_t i = 0; i < fmus.size(); ++i)
        {
          if (fmus[i]->getNextEventTimeDefined() && (tnext > fmus[i]->getNextEventTime()) && (time < fmus[i]->getNextEventTime()))
            tnext = fmus[i]->getNextEventTime();

          if(fmus[i]->getTerminateSimulation())
          {
            logInfo("Simulation terminated by FMU " + std::string(fmus[i]->getFullCref()) + " at time " + std::to_string(time));
            getModel().setStopTime(time);
            terminated = true;
          }
        }

        // emit the right limit of the event
        updateInputs(eventGraph);
        if (isTopLevelSystem())
          getModel().emit(time, true);
      }
      else
      {
        // Ok, event must be little earlier
        event_time -= step_size_adjustment;
      }
    }
  }

  for (size_t i=0; i < fmus.size(); ++i)
  {
    if (nStates[i] > 0)
    {
      free(states_backup[i]);
      free(states_der_backup[i]);
    }
  }

  return oms_status_ok;
}

oms_status_enu_t oms::SystemSC::doStepCVODE()
{
  fmi2Status fmistatus;
  oms_status_enu_t status;
  int flag;

  fmi2Real end_time = std::min(time + maximumStepSize, getModel().getStopTime());

  // find next time event
  fmi2Real tnext = end_time+1.0;
  for (size_t i = 0; i < fmus.size(); ++i)
  {
    if (fmus[i]->getNextEventTimeDefined() && (tnext > fmus[i]->getNextEventTime()))
      tnext = fmus[i]->getNextEventTime();

    if(fmus[i]->getTerminateSimulation())
    {
      logInfo("Simulation terminated by FMU " + std::string(fmus[i]->getFullCref()) + " at time " + std::to_string(time));
      getModel().setStopTime(time);
      time = end_time;
    }
  }
  snapToEventTime(end_time, tnext);
  logDebug("tnext: " + std::to_string(tnext));

  while (time < end_time)
  {
    const fmi3Float64 tout = std::min(tnext, end_time);

    // CVode rejects an interval it cannot tell apart from zero (CV_TOO_CLOSE)
    // There is nothing left to integrate in it; assume end_time is reached.
    if (tout - time < 2.0 * SUN_UNIT_ROUNDOFF * std::max(std::fabs(time), std::fabs(tout)))
    {
      logDebug("CVode: skipping degenerate interval " + std::to_string(time) + " -> " + std::to_string(tout));
      time = end_time;
      break;
    }

    logDebug("CVode: " + std::to_string(time) + " -> " + std::to_string(tout));
    for (size_t j=0, k=0; j < fmus.size(); ++j)
      for (size_t i=0; i < nStates[j]; ++i, ++k)
        NV_Ith_S(solverData.cvode.y, k) = states[j][i];

    if (singleSteps)
    {
      flag = CVodeSetStopTime(solverData.cvode.mem, tout);
      if (flag < 0) return logError("SUNDIALS_ERROR: CVodeSetStopTime() failed with flag = " + std::to_string(flag));
    }
    flag = CVode(solverData.cvode.mem, tout, solverData.cvode.y, &time, singleSteps ? CV_ONE_STEP : CV_NORMAL);

    for (size_t i = 0, j=0; i < fmus.size(); ++i)
    {
      if (0 == nStates[i])
        continue;

      for (size_t k = 0; k < nStates[i]; k++, j++)
        states[i][k] = NV_Ith_S(solverData.cvode.y, j);

      // set states
      status = fmus[i]->setContinuousStates(states[i]);
      if (oms_status_ok != status) return status;
    }

    if (flag == CV_ROOT_RETURN || time == tnext)
    {
      logDebug("event found!!! " + std::to_string(time));

      // set time
      for (const auto& component : getComponents())
        component.second->setTime(time);

      for (size_t i = 0; i < fmus.size(); ++i)
      {
        status = fmus[i]->completedIntegratorStep(true, callEventUpdate[i], terminateSimulation[i]);
        if (oms_status_ok != status) return status;
      }

      // emit the left limit of the event (if it hasn't already been emitted)
      if (isTopLevelSystem())
        getModel().emit(time, false);

      // Enter event mode and handle discrete state updates for each FMU
      for (size_t i = 0; i < fmus.size(); ++i)
      {
        status = fmus[i]->enterEventMode();
        if (oms_status_ok != status) return status;

        fmus[i]->doEventIteration();
      }

      updateInputs(eventGraph);

      for (size_t i = 0; i < fmus.size(); ++i)
      {
        status = fmus[i]->enterContinuousTimeMode();
        if (oms_status_ok != status) return status;
      }

      for (size_t i = 0; i < fmus.size(); ++i)
      {
        if (0 == nStates[i])
          continue;

        status = fmus[i]->getContinuousStates(states[i]);
        if (oms_status_ok != status) return status;
      }

      // find next time event
      tnext = end_time+1.0;
      for (size_t i = 0; i < fmus.size(); ++i)
      {
        if (fmus[i]->getNextEventTimeDefined() && (tnext > fmus[i]->getNextEventTime()))
          tnext = fmus[i]->getNextEventTime();

        if(fmus[i]->getTerminateSimulation())
        {
          logInfo("Simulation terminated by FMU " + std::string(fmus[i]->getFullCref()) + " at time " + std::to_string(time));
          getModel().setStopTime(time);
          time = end_time;
        }
      }
      logDebug("tnext: " + std::to_string(tnext));

      // emit the right limit of the event
      updateInputs(eventGraph);
      if (isTopLevelSystem())
        getModel().emit(time, true);

      for (size_t i = 0; i < fmus.size(); ++i)
      {
        if (0 == nStates[i])
          continue;

        status = fmus[i]->getContinuousStates(states[i]);
        if (oms_status_ok != status) return status;
      }

      for (size_t j=0, k=0; j < fmus.size(); ++j)
        for (size_t i=0; i < nStates[j]; ++i, ++k)
          NV_Ith_S(solverData.cvode.y, k) = states[j][i];

      flag = CVodeReInit(solverData.cvode.mem, time, solverData.cvode.y);
      if (flag < 0) return logError("SUNDIALS_ERROR: CVodeReInit() failed with flag = " + std::to_string(flag));

      continue;
    }

    if (flag == CV_SUCCESS || flag == CV_TSTOP_RETURN)
    {
      logDebug("CVode completed successfully at t = " + std::to_string(time));

      // set time
      for (const auto& component : getComponents())
        component.second->setTime(time);

      for (size_t i = 0; i < fmus.size(); ++i)
      {
        status = fmus[i]->completedIntegratorStep(true, callEventUpdate[i], terminateSimulation[i]);
        if (oms_status_ok != status) return status;

        if (0 == nStates[i])
          continue;

        status = fmus[i]->getContinuousStates(states[i]);
        if (oms_status_ok != status) return status;
      }

      if (time < tout)
        continue;

      updateInputs(simulationGraph);
      if (isTopLevelSystem())
        getModel().emit(time, false);
    }
    else
      return logError("CVode failed with flag = " + std::to_string(flag));
  }

  return oms_status_ok;

}

/**
 * \brief IDACalcIC over the point the components hold, then read the consistent
 *        point back into them.
 *
 * The components initialize on their own, each consistent with itself but not
 * necessarily with the coupled system; and after an event the same is true
 * again. IDA_YA_YDP_INIT solves for the algebraic unknowns and the derivatives
 * of the differential ones, keeping the states where they are.
 */
oms_status_enu_t oms::SystemSC::calcConsistentInitialConditions(double tout)
{
  // IDACalcIC wants a time it may integrate towards; anything but the current
  // one will do, and the step it takes is thrown away.
  if (tout <= time)
    tout = time + 1.0;

  int flag = IDACalcIC(solverData.ida.mem, IDA_YA_YDP_INIT, tout);
  if (flag < 0)
    return logError("SUNDIALS_ERROR: IDACalcIC() failed with flag = " + std::to_string(flag) +
                    " at time " + std::to_string(time) +
                    " (the coupled DAE has no consistent point there, or its Jacobian is singular)");

  flag = IDAGetConsistentIC(solverData.ida.mem, solverData.ida.y, solverData.ida.yp);
  if (flag < 0)
    return logError("SUNDIALS_ERROR: IDAGetConsistentIC() failed with flag = " + std::to_string(flag));

  // Leave the components standing at the consistent point, so what is emitted
  // and what the next step starts from agree with it.
  return setDaePoint(time, solverData.ida.y, solverData.ida.yp);
}

oms_status_enu_t oms::SystemSC::doStepIDA()
{
  oms_status_enu_t status;
  int flag;

  double end_time = std::min(time + maximumStepSize, getModel().getStopTime());

  // find next time event
  double tnext = end_time + 1.0;
  for (size_t i = 0; i < fmus.size(); ++i)
  {
    if (fmus[i]->getNextEventTimeDefined() && (tnext > fmus[i]->getNextEventTime()))
      tnext = fmus[i]->getNextEventTime();

    if (fmus[i]->getTerminateSimulation())
    {
      logInfo("Simulation terminated by FMU " + std::string(fmus[i]->getFullCref()) + " at time " + std::to_string(time));
      getModel().setStopTime(time);
      time = end_time;
    }
  }
  snapToEventTime(end_time, tnext);

  while (time < end_time)
  {
    const double tout = std::min(tnext, end_time);

    // Nothing left to integrate in an interval IDA cannot tell apart from zero.
    if (tout - time < 2.0 * SUN_UNIT_ROUNDOFF * std::max(std::fabs(time), std::fabs(tout)))
    {
      logDebug("IDA: skipping degenerate interval " + std::to_string(time) + " -> " + std::to_string(tout));
      time = end_time;
      break;
    }

    logDebug("IDA: " + std::to_string(time) + " -> " + std::to_string(tout));
    if (singleSteps)
    {
      flag = IDASetStopTime(solverData.ida.mem, tout);
      if (flag < 0) return logError("SUNDIALS_ERROR: IDASetStopTime() failed with flag = " + std::to_string(flag));
    }
    flag = IDASolve(solverData.ida.mem, tout, &time, solverData.ida.y, solverData.ida.yp, singleSteps ? IDA_ONE_STEP : IDA_NORMAL);
    if (IDA_ERR_FAIL == flag && !solverData.ida.suppressAlg)
    {
      // The error test keeps failing at the smallest step: algebraic unknowns
      // that are badly scaled against the states can cause that. They follow
      // from the differential unknowns, so go on with the error test on the
      // differential ones only (as the OpenModelica runtime does in DAE mode).
      logInfo("system \"" + std::string(getFullCref()) + "\": IDA's error test failed at time " + std::to_string(time) + "; continuing with the error test on the differential unknowns only");
      solverData.ida.suppressAlg = true;
      flag = IDASetSuppressAlg(solverData.ida.mem, SUNTRUE);
      if (flag < 0) return logError("SUNDIALS_ERROR: IDASetSuppressAlg() failed with flag = " + std::to_string(flag));
      flag = IDAReInit(solverData.ida.mem, time, solverData.ida.y, solverData.ida.yp);
      if (flag < 0) return logError("SUNDIALS_ERROR: IDAReInit() failed with flag = " + std::to_string(flag));
      continue;
    }
    if (flag < 0)
      return logError("IDA failed with flag = " + std::to_string(flag) + " at time " + std::to_string(time));

    // The components stand at the point IDA returned.
    status = setDaePoint(time, solverData.ida.y, solverData.ida.yp);
    if (oms_status_ok != status) return status;

    for (const auto& component : getComponents())
      component.second->setTime(time);

    for (size_t i = 0; i < fmus.size(); ++i)
    {
      status = fmus[i]->completedIntegratorStep(true, callEventUpdate[i], terminateSimulation[i]);
      if (oms_status_ok != status) return status;
    }

    if (IDA_ROOT_RETURN == flag || time == tnext)
    {
      logDebug("event found!!! " + std::to_string(time));

      // emit the left limit of the event
      if (isTopLevelSystem())
        getModel().emit(time, false);

      for (size_t i = 0; i < fmus.size(); ++i)
      {
        status = fmus[i]->enterEventMode();
        if (oms_status_ok != status) return status;

        fmus[i]->doEventIteration();
      }

      {
        // As during initialization: the loops are the integrator's, and
        // calcConsistentInitialConditions() below closes them.
        std::vector<bool> allLoops = allLoopsOf(eventGraph);
        updateInputsInternal(eventGraph, &allLoops);
      }

      for (size_t i = 0; i < fmus.size(); ++i)
      {
        status = fmus[i]->enterContinuousTimeMode();
        if (oms_status_ok != status) return status;
      }

      // find next time event
      tnext = end_time + 1.0;
      for (size_t i = 0; i < fmus.size(); ++i)
      {
        if (fmus[i]->getNextEventTimeDefined() && (tnext > fmus[i]->getNextEventTime()))
          tnext = fmus[i]->getNextEventTime();

        if (fmus[i]->getTerminateSimulation())
        {
          logInfo("Simulation terminated by FMU " + std::string(fmus[i]->getFullCref()) + " at time " + std::to_string(time));
          getModel().setStopTime(time);
          time = end_time;
        }
      }

      // The event moved the components; take the point they hold now, restart
      // IDA there and let it find a consistent one again — the algebraic
      // unknowns and the derivatives need not have survived the event.
      status = getDaePoint(solverData.ida.y, solverData.ida.yp);
      if (oms_status_ok != status) return status;

      flag = IDAReInit(solverData.ida.mem, time, solverData.ida.y, solverData.ida.yp);
      if (flag < 0) return logError("SUNDIALS_ERROR: IDAReInit() failed with flag = " + std::to_string(flag));

      status = calcConsistentInitialConditions(std::min(tnext, end_time));
      if (oms_status_ok != status) return status;

      // emit the right limit of the event
      {
        std::vector<bool> allLoops = allLoopsOf(eventGraph);
        updateInputsInternal(eventGraph, &allLoops);
      }
      if (isTopLevelSystem())
        getModel().emit(time, true);

      continue;
    }

    if (time < tout)
      continue;

    updateInputs(simulationGraph);
    if (isTopLevelSystem())
      getModel().emit(time, false);
  }

  return oms_status_ok;
}

oms_status_enu_t oms::SystemSC::stepUntil(double stopTime)
{
  CallClock callClock(clock);
  const double startTime=time;

  if (Flags::ProgressBar())
    logInfo("step SC system [" + std::to_string(startTime) + "; " + std::to_string(stopTime) + "] with step size [" + std::to_string(initialStepSize) + "; " + std::to_string(minimumStepSize) + "; " + std::to_string(maximumStepSize) + "]");

  // main simulation loop
  oms_status_enu_t status = oms_status_ok;
  while (time < std::min(stopTime, getModel().getStopTime()) && oms_status_ok == status)
  {
    status = doStep();
    if (status != oms_status_ok)
      logWarning("Bad return code at time " + std::to_string(time));

    if (isTopLevelSystem() && Flags::ProgressBar())
      Log::ProgressBar(startTime, stopTime, time);
  }

  if (isTopLevelSystem() && Flags::ProgressBar())
    Log::TerminateBar();

  return status;
}

oms_status_enu_t oms::SystemSC::updateInputs(DirectedGraph& graph)
{
  return updateInputsInternal(graph, nullptr);
}

oms_status_enu_t oms::SystemSC::updateInputsInternal(DirectedGraph& graph, const std::vector<bool>* liftedLoops)
{
  CallClock callClock(clock);
  oms_status_enu_t status;
  int loopNum = 0;

  // input := output
  const std::vector< scc_t >& sortedConnections = graph.getSortedConnections();
  updateAlgebraicLoops(sortedConnections, graph);

  for(size_t i=0; i<sortedConnections.size(); i++)
  {
    if (!sortedConnections[i].thisIsALoop)
    {
      int output = sortedConnections[i].connections[0].first;
      int input = sortedConnections[i].connections[0].second;

      if (graph.getNodes()[input].getType() == oms_signal_type_real)
      {
        double value = 0.0;
        if (oms_status_ok != getReal(graph.getNodes()[output].getName(), value)) return oms_status_error;

        // Check for unit conversion and suppressUnitConversion. Set the value multiplied by factor.
        // By default, factor = 1.0. For example, mm to m will be (factor * value) => (1e-3 * value).
        if (sortedConnections[i].suppressUnitConversion)
          value = value;
        else
          value = sortedConnections[i].factor*value;

        // Check for linear transformation. Set the value multiplied by factor and added by offset i.e. (factor * value + offset).
        if (sortedConnections[i].linearTransformation.isSet)
          value = sortedConnections[i].linearTransformation.factor*value + sortedConnections[i].linearTransformation.offset;

        if (oms_status_ok != setReal(graph.getNodes()[input].getName(), value)) return oms_status_error;
      }
      else if (graph.getNodes()[input].getType() == oms_signal_type_integer || graph.getNodes()[input].getType() == oms_signal_type_enum)
      {
        int value = 0.0;
        if (oms_status_ok != getInteger(graph.getNodes()[output].getName(), value)) return oms_status_error;
        if (oms_status_ok != setInteger(graph.getNodes()[input].getName(), value)) return oms_status_error;
      }
      else if (graph.getNodes()[input].getType() == oms_signal_type_boolean)
      {
        bool value = 0.0;
        if (oms_status_ok != getBoolean(graph.getNodes()[output].getName(), value)) return oms_status_error;
        if (oms_status_ok != setBoolean(graph.getNodes()[input].getName(), value)) return oms_status_error;
      }
      else
        return logError_InternalError;
    }
    else
    {
      // A loop IDA owns is already satisfied by the point it set; solving it
      // again here would fight the integrator for the same unknowns.
      const bool lifted = liftedLoops && loopNum < static_cast<int>(liftedLoops->size()) && (*liftedLoops)[loopNum];
      if (!lifted)
      {
        status = solveAlgLoop(graph, loopNum);
        if (oms_status_ok != status)
        {
          forceLoopsToBeUpdated();
          return status;
        }
      }
      loopNum++;
    }
  }
  return oms_status_ok;
}
