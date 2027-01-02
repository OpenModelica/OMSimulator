/*
 * This file is part of OpenModelica.
 *
 * Copyright (c) 1998-2027, Open Source Modelica Consortium (OSMC),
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

#include "Component.h"

#include "Flags.h"
#include "Model.h"
#include "OMSFileSystem.h"
#include "System.h"

#include <cstring>
#include <stdarg.h>

void oms::fmi2logger(fmi2ComponentEnvironment env, fmi2String instanceName, fmi2Status status, fmi2String category, fmi2String message, ...)
{
  if ((status == fmi2OK || status == fmi2Pending) && !logDebugEnabled())
  {
    // When frequently called for debug logging during simulation, avoid costly formatting.
    return;
  }

  int len;
  char msg[1000];
  va_list argp;
  va_start(argp, message);
  len = vsnprintf(msg, 1000, message, argp);

  if (Flags::SuppressPath())
  {
    // Remove path information from instanceName
    const char* lastSlash = strrchr(instanceName, '/');
    const char* lastBackslash = strrchr(instanceName, '\\');
    const char* lastSeparator = lastSlash > lastBackslash ? lastSlash : lastBackslash;
    if (lastSeparator)
      instanceName = lastSeparator + 1;
  }

  switch (status)
  {
  case fmi2OK:
    logDebug("[fmi2OK] " + std::string(instanceName) + "/" + std::string(category) + ": " + msg);
    break;
  case fmi2Pending:
    logDebug("[fmi2Pending] " + std::string(instanceName) + "/" + std::string(category) + ": " + msg);
    break;
  case fmi2Warning:
    logWarning("[fmi2Warning] " + std::string(instanceName) + "/" + std::string(category) + ": " + msg);
    break;
  case fmi2Discard:
    logError("[fmi2Discard] " + std::string(instanceName) + "/" + std::string(category) + ": " + msg);
    break;
  case fmi2Error:
    logError("[fmi2Error] " + std::string(instanceName) + "/" + std::string(category) + ": " + msg);
    break;
  case fmi2Fatal:
    logError("[fmi2Fatal] " + std::string(instanceName) + "/" + std::string(category) + ": " + msg);
    break;
  default:
    logError("[unknown] " + std::string(instanceName) + "/" + std::string(category) + ": " + msg);
    break;
  }
}

void oms::fmi3logger(fmi3InstanceEnvironment env, fmi3Status status, fmi3String category, fmi3String message)
{
  if (status == fmi3OK && !logDebugEnabled())
  {
    // When frequently called for debug logging during simulation, avoid costly formatting.
    return;
  }

  std::string msg = message; // Directly use the message as a string.

  switch (status)
  {
  case fmi3OK:
    logDebug("[fmi3OK] " + std::string(category) + ": " + msg);
    break;
  case fmi3Warning:
    logWarning("[fmi3Warning] " + std::string(category) + ": " + msg);
    break;
  case fmi3Discard:
    logError("[fmi3Discard] " + std::string(category) + ": " + msg);
    break;
  case fmi3Error:
    logError("[fmi3Error] " + std::string(category) + ": " + msg);
    break;
  case fmi3Fatal:
    logError("[fmi3Fatal] "  + std::string(category) + ": " + msg);
    break;
  default:
    logError("[unknown] " + std::string(category) + ": " + msg);
    break;
  }
}

oms::Component::Component(const ComRef& cref, oms_component_enu_t type, System* parentSystem, const std::string& path)
  : element(oms_element_component, cref), cref(cref), type(type), parentSystem(parentSystem), path(path)
{
  connectors.push_back(NULL);
  element.setConnectors(&connectors[0]);
}

oms::Component::~Component()
{
  for (const auto& connector : connectors)
    if (connector)
      delete connector;
}

void oms::Component::setVariablesInResults(const SignalMatcher& matches, bool enabled, const std::vector<Variable>& variables, const std::string& exportName, std::vector<bool>& exportVariables) const
{
  const ComRef prefix = exportName.empty() ? getFullCref() : ComRef(exportName);
  for (size_t i = 0; i < variables.size(); ++i)
    if (exportVariables[i] != enabled && matches(std::string(prefix + variables[i].getCref())))
      exportVariables[i] = enabled;
}

oms::ComRef oms::Component::getFullCref() const
{
  return parentSystem->getFullCref() + cref;
}

oms::Model& oms::Component::getModel() const
{
  return parentSystem->getModel();
}

template <typename T>
oms_status_enu_t oms::Component::startValueNotAvailable(const ComRef& cref, T& value, bool logErrorInVirgin) const
{
  if (getModel().validState(oms_modelState_instantiated))
  {
    // FMI forbids fmi2GetXXX in the Instantiated state, so calculated values are not available yet
    value = T();
    return logWarning("no start value available for signal " + std::string(getFullCref() + cref) + " before initialization, returning 0; call getValue after initialize() to get the calculated value");
  }

  if (logErrorInVirgin)
    return logError("no start value set or available for signal: " + std::string(getFullCref() + cref));
  return oms_status_error;
}

template oms_status_enu_t oms::Component::startValueNotAvailable<double>(const ComRef&, double&, bool) const;
template oms_status_enu_t oms::Component::startValueNotAvailable<int>(const ComRef&, int&, bool) const;
template oms_status_enu_t oms::Component::startValueNotAvailable<bool>(const ComRef&, bool&, bool) const;
template oms_status_enu_t oms::Component::startValueNotAvailable<std::string>(const ComRef&, std::string&, bool) const;

oms_status_enu_t oms::Component::deferInput(const ComRef& cref, oms_signal_type_enu_t type, double value)
{
  for (auto& input : deferredInputs)
  {
    if (input.cref == cref)
    {
      input.value = value;
      return oms_status_ok;
    }
  }

  double current = 0.0;
  oms_status_enu_t status;
  switch (type)
  {
    case oms_signal_type_real:
      status = getReal(cref, current);
      break;

    case oms_signal_type_integer:
    case oms_signal_type_enum:
    {
      int v = 0;
      status = getInteger(cref, v);
      current = v;
      break;
    }

    case oms_signal_type_boolean:
    {
      bool v = false;
      status = getBoolean(cref, v);
      current = v ? 1.0 : 0.0;
      break;
    }

    default:
      return logError_InternalError;
  }
  if (oms_status_ok != status)
    return status;

  if (current == value)
    return oms_status_ok;

  deferredInputs.push_back({cref, type, value});
  return parentSystem->handleDeferredInputs();
}

oms_status_enu_t oms::Component::applyDeferredInputs()
{
  std::vector<DeferredInput> inputs;
  inputs.swap(deferredInputs);

  for (const auto& input : inputs)
  {
    oms_status_enu_t status;
    switch (input.type)
    {
      case oms_signal_type_real:
        status = setReal(input.cref, input.value);
        break;

      case oms_signal_type_integer:
      case oms_signal_type_enum:
        status = setInteger(input.cref, static_cast<int>(input.value));
        break;

      case oms_signal_type_boolean:
        status = setBoolean(input.cref, input.value != 0.0);
        break;

      default:
        return logError_InternalError;
    }
    if (oms_status_ok != status)
      return status;
  }
  return oms_status_ok;
}

oms::Connector* oms::Component::getConnector(const ComRef& cref)
{
  for (auto &connector : connectors) {
    if (connector && connector->getName() == cref) 
      return connector;
  }

  return NULL;
}

oms_status_enu_t oms::Component::deleteConnector(const ComRef& cref)
{
  for (int i=0; i<connectors.size(); ++i)
  {
    if (connectors[i] && connectors[i]->getName() == cref)
    {
      // delete startValues associated with components connector
      Component* component = parentSystem->getComponent(getCref());
      component->deleteStartValue(cref);
      delete connectors[i];
      connectors.pop_back();
      connectors[i] = connectors.back();
      connectors.back() = NULL;
      element.setConnectors(&connectors[0]);
      return oms_status_ok;
    }
  }

  return oms_status_error;
}

oms_status_enu_t oms::Component::rename(const oms::ComRef& newCref)
{
  ComRef oldCref = this->cref;
  this->cref = newCref;
  this->renameValues(oldCref, newCref); // rename values in ssv files (only for FMUs)
  return oms_status_ok;
}
