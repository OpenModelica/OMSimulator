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

#include "ComponentFMU3ME.h"

#include "Flags.h"
#include "Logging.h"
#include "Model.h"
#include "OMSFileSystem.h"
#include "ssd/Tags.h"
#include "System.h"
#include "SystemSC.h"
#include "Scope.h"

#include <fmi4c.h>
#include <regex>
#include <unordered_set>
#include <cmath>
#include <iostream>

oms::ComponentFMU3ME::ComponentFMU3ME(const ComRef& cref, System* parentSystem, const std::string& fmuPath)
  : oms::Component(cref, oms_component_fmu3, parentSystem, fmuPath), fmuInfo(fmuPath)
{
}

oms::ComponentFMU3ME::~ComponentFMU3ME()
{
  if (instance && oms_modelState_virgin != getModel().getModelState())
    fmi3_freeInstance(instance);

  fmi4c_freeFmu(fmu);
}

oms::Component* oms::ComponentFMU3ME::NewComponent(const oms::ComRef& cref, oms::System* parentSystem, const std::string& fmuPath, std::string replaceComponent)
{
  if (!cref.isValidIdent())
  {
    logError_InvalidIdent(cref);
    return NULL;
  }

  if (!parentSystem)
  {
    logError_InternalError;
    return NULL;
  }

  // replaceComponent string will be used to avoid name conflicts when replacing a fmu with oms_replaceSubModel(), the default is ""

  filesystem::path temp_root(parentSystem->getModel().getTempDirectory());
  filesystem::path temp_temp = temp_root / "temp";
  filesystem::path relFMUPath = parentSystem->copyResources() ? (filesystem::path("resources") / (parentSystem->getUniqueID() + "_" + replaceComponent + std::string(cref) + ".fmu")) : filesystem::path(fmuPath);
  filesystem::path absFMUPath = temp_root / relFMUPath;

  ComponentFMU3ME* component = new ComponentFMU3ME(cref, parentSystem, relFMUPath.generic_string());

  /* parse the modeldescription.xml at top level to get the GUID to check whether instance already exist
   * so we don't need to unpack the fmu, and also parse start values before instantiating fmu's
  */
  std::string guid_ = "";
  filesystem::path modelDescriptionPath;
  /*
  * check for modeldescription path from file system or temp directory
  * because when importingSnapshot the path will be resources/0001_tank1.fmu
  */
  if (parentSystem->copyResources())
    modelDescriptionPath = fmuPath;
  else
    modelDescriptionPath = parentSystem->getModel().getTempDirectory() / filesystem::path(fmuPath);

  component->values.parseModelDescriptionFmi3(modelDescriptionPath, guid_);

  /*
   * check if instance of an fmu already exist by using guid of the fmu
   * if instance exist use the existing instance path
   * eg: tank1 => resources /0001_tank1.fmu
   *     tank2 => resources /0001_tank1.fmu
  */
  auto it = parentSystem->fmuGuid.find(guid_);
  if (it == parentSystem->fmuGuid.end())
    parentSystem->fmuGuid[guid_] = relFMUPath;
  else
  {
    // instance exists and update the FMU path to already existing instance
    relFMUPath = parentSystem->fmuGuid[guid_];
    absFMUPath = temp_root / relFMUPath;
    component->setPath(relFMUPath.generic_string());
  }

  // Copy the resource to the temp directory of the model? We don't want have
  // to copy resources if importing an SSP file or snapshot.
  if (parentSystem->copyResources() && !filesystem::exists(absFMUPath))
    oms_copy_file(filesystem::path(fmuPath), absFMUPath);

  // set temp directory
  filesystem::path tempDir = temp_temp / relFMUPath.stem();
  component->setTempDir(tempDir.string());

  bool dirExist = true;
  if (!filesystem::is_directory(tempDir))
  {
    dirExist = false;
    if (!filesystem::create_directory(tempDir))
    {
      logError("Creating temp directory for component \"" + std::string(cref) + "\" failed");
      return NULL;
    }
  }

  // unpack the fmu in temp directory
  oms::Scope::miniunz(modelDescriptionPath.generic_string().c_str(), tempDir.generic_string().c_str());

  // load the unpacked fmu and parse modelDescription.xml
  component->fmu = fmi4c_loadUnzippedFmu(cref.c_str(), tempDir.generic_string().c_str());
  if (!component->fmu)
  {
    logError("Error parsing modelDescription.xml");
    delete component;
    return NULL;
  }

  fmiVersion_t version = fmi4c_getFmiVersion(component->fmu);
  if (fmiVersion3 != version)
  {
    switch (version)
    {
      case fmiVersionUnknown:
      {
        logError("Unsupported FMI version: unknown");
        break;
      }
      case fmiVersion1:
      {
        logError("Unsupported FMI version: 1");
        break;
      }
      case fmiVersion2:
      {
        logError("Unsupported FMI version: 2");
        break;
      }
      default:
      {
        logError("Unsupported FMI version");
        break;
      }
    }
    delete component;
    return NULL;
  }

  if (!fmi3_supportsModelExchange(component->fmu))
  {
    logError("FMU \"" + std::string(cref) + "\" doesn't support model exchange mode.");
    delete component;
    return NULL;
  }

  // fmi-ls-dae: a Model Exchange FMU may carry a DAE formulation beside its ODE
  // face. Nothing changes until the system asks for DAE mode; here we only learn
  // that the FMU has one, and remember the state derivatives it pairs with its
  // states (the model description's own <ContinuousStateDerivative> order, which
  // is the order fmi3GetContinuousStates uses).
  if (component->lsDae.load(tempDir.generic_string()))
  {
    const int n = fmi3_getNumberOfModelStructureContinuousStateDerivatives(component->fmu);
    for (int i = 0; i < n; ++i)
      component->derivativeVrs.push_back(
          fmi3_getModelStructureValueReference(fmi3_getModelStructureContinuousStateDerivative(component->fmu, i)));
    logInfo("FMU \"" + std::string(cref) + "\" carries a DAE formulation (fmi-ls-dae " +
            component->lsDae.getVersion() + "): " + std::to_string(component->lsDae.getResiduals().size()) +
            " residuals over " + std::to_string(component->derivativeVrs.size()) + " states and " +
            std::to_string(component->lsDae.getAlgebraicVariables().size()) + " algebraic variables");

    // An acausal component: its terminals are connected here, and the
    // residuals that stand for their flows are replaced by the equations of
    // those connections.
    if (component->lsDaeAcausal.load(tempDir.generic_string()))
    {
      if (!component->terminals.load(tempDir.generic_string()))
      {
        logWarning("FMU \"" + std::string(cref) + "\" carries an acausal manifest (" + LsDaeAcausalManifest::name() +
                   ") but no terminals; it cannot be connected acausally");
        component->lsDaeAcausal = LsDaeAcausalManifest();
      }
      else
        logInfo("FMU \"" + std::string(cref) + "\" is an acausal component (" + LsDaeAcausalManifest::name() + " " +
                component->lsDaeAcausal.getVersion() + "): " + std::to_string(component->terminals.getTerminals().size()) +
                " terminal(s), " + std::to_string(component->lsDaeAcausal.getConnectorResiduals().size()) +
                " connector residual(s)" + (component->lsDaeAcausal.getStreamResiduals().empty() ? std::string() :
                ", " + std::to_string(component->lsDaeAcausal.getStreamResiduals().size()) + " stream residual(s)"));
    }
  }

  // update FMU info
  component->fmuInfo.update(oms_component_fmu3, component->fmu);
  component->omsfmi3logger = oms::fmi3logger;
  //component->nEventIndicators = fmi3_getNumberOfModelStructureEventIndicators(component->fmu);

  // create a list of all variables using fmi4c variable structure
  component->allVariables.reserve(fmi3_getNumberOfVariables(component->fmu));
  component->exportVariables.reserve(fmi3_getNumberOfVariables(component->fmu));
  for (unsigned int i = 0; i < fmi3_getNumberOfVariables(component->fmu); ++i)
  {
    oms::Variable v(component->fmu, i, oms_component_fmu3);
    if (v.getIndex() != i)
    {
      logError("Index mismatch " + std::to_string(v.getIndex()) + " != " + std::to_string(i) + ".\nPlease report the problem to the dev team: https://github.com/OpenModelica/OMSimulator/issues/new?assignees=&labels=&template=bug_report.md");
      delete component;
      return NULL;
    }
    auto derivative = component->values.modelDescriptionDerivatives.find(v.getCref());
    if (v.isSupported() && derivative != component->values.modelDescriptionDerivatives.end() && oms_signal_type_real == v.getType())
      v.markAsFMI3Derivative(derivative->second);

    // extract continuous-time derivatives
    if (v.isSupported() && v.isContinuousTimeDer())
      component->derivatives.push_back(v.getIndex());

    component->allVariables.push_back(v);
    component->exportVariables.push_back(true);
  }

  // mark states and continuous-time states; getStateIndex() is the state's value reference
  for (unsigned int i = 0; i < fmi3_getNumberOfVariables(component->fmu); ++i)
  {
    const oms::Variable& der = component->allVariables[i];
    if (!der.isDer())
      continue;

    oms::Variable* state = nullptr;
    for (auto& v : component->allVariables)
      if (v.getValueReferenceFMI3() == der.getStateIndex())
        state = &v;
    if (!state)
    {
      logError(std::string(cref) + ": invalid modelDescription.xml: " + std::string(der.getCref()) + " has derivative=\"" + std::to_string(der.getStateIndex()) + "\", which is not a value reference of a variable");
      delete component;
      return NULL;
    }

    if (der.isContinuousTimeDer())
      state->markAsContinuousTimeState(i);
    else
      state->markAsState(i);
  }

  // create some special variable maps
  for (auto const& v : component->allVariables)
  {
    if (!v.isSupported())
    {
      component->exportVariables.push_back(false);
      continue;
    }
    if (v.isInput())
      component->inputs.push_back(v.getIndex());
    else if (v.isOutput())
    {
      component->outputs.push_back(v.getIndex());
      component->outputsGraph.addNode(Connector(oms_causality_output, v.getType(), v.getCref(), component->getFullCref()));
    }
    else if (v.isParameter())
      component->parameters.push_back(v.getIndex());
    else if (v.isCalculatedParameter())
      component->calculatedParameters.push_back(v.getIndex());

    if (v.isInitialUnknown())
      component->initialUnknownsGraph.addNode(Connector(v.getCausality(), v.getType(), v.getCref(), component->getFullCref()));

    component->exportVariables.push_back(v.isInput() || v.isOutput());
  }

  // create connectors
  while (component->connectors.size() > 0 && NULL == component->connectors.back())
    component->connectors.pop_back();

  int j = 1;
  int size = 1 + component->inputs.size();
  for (const auto& i : component->inputs)
  {
    component->connectors.push_back(new Connector(oms_causality_input, component->allVariables[i].getType(), component->allVariables[i].getCref(), component->getFullCref(), j++/(double)size));
    component->connectors.back()->setNumericType(component->allVariables[i].getNumericType());
  }
  j = 1;
  size = 1 + component->outputs.size();
  for (const auto& i : component->outputs)
  {
    component->connectors.push_back(new Connector(oms_causality_output, component->allVariables[i].getType(), component->allVariables[i].getCref(), component->getFullCref(), j++/(double)size));
    component->connectors.back()->setNumericType(component->allVariables[i].getNumericType());
  }
  for (const auto& i : component->parameters)
  {
    component->connectors.push_back(new Connector(oms_causality_parameter, component->allVariables[i].getType(), component->allVariables[i].getCref(), component->getFullCref()));
    component->connectors.back()->setNumericType(component->allVariables[i].getNumericType());
  }
  for (const auto& i : component->calculatedParameters)
  {
    component->connectors.push_back(new Connector(oms_causality_calculatedParameter, component->allVariables[i].getType(), component->allVariables[i].getCref(), component->getFullCref()));
    component->connectors.back()->setNumericType(component->allVariables[i].getNumericType());
  }
  // The members of an acausal component's terminals that are not inputs or
  // outputs, connected acausally (SSP kind "unspecified"). A stream member is
  // connected by its stream variable; the variable that stands for its inStream
  // is the importer's to compute.
  if (component->lsDaeAcausal.isValid())
  {
    auto addConnector = [&](const Terminals::Terminal& terminal, const std::string& variableName) {
      const std::string resolved = component->terminals.resolveAlias(variableName);
      const Variable* v = component->getVariable(ComRef(resolved));
      if (!v)
      {
        logWarning("FMU \"" + std::string(cref) + "\": terminal \"" + terminal.name + "\" names an unknown variable \"" + variableName + "\"");
        return;
      }
      if (resolved == variableName && (v->isInput() || v->isOutput()))
        return;   // a causal signal, already a connector
      // A (calculated) parameter of a terminal, e.g. the fixed pressure of a
      // boundary, is connected acausally like the other members.
      for (auto it = component->connectors.begin(); it != component->connectors.end(); ++it)
        if ((*it)->getName() == ComRef(variableName))
        {
          delete *it;
          component->connectors.erase(it);
          break;
        }
      component->connectors.push_back(new Connector(oms_causality_bidir, v->getType(), ComRef(variableName), component->getFullCref()));
      component->connectors.back()->setNumericType(v->getNumericType());
    };
    for (const Terminals::Terminal& terminal : component->terminals.getTerminals())
    {
      for (const Terminals::Member& member : terminal.members)
        addConnector(terminal, member.variableName);
      for (const Terminals::StreamMember& member : terminal.streamMembers)
        addConnector(terminal, member.outStreamVariableName);
    }
  }

  component->connectors.push_back(NULL);
  component->element.setConnectors(&component->connectors[0]);

  if (oms_status_ok != component->initializeDependencyGraph_initialUnknowns())
  {
    logError(std::string(cref) + ": Couldn't initialize dependency graph for initial unknowns.");
    delete component;
    return NULL;
  }
  if (oms_status_ok != component->initializeDependencyGraph_outputs())
  {
    logError(std::string(cref) + ": Couldn't initialize dependency graph for simulation unknowns.");
    delete component;
    return NULL;
  }

  // set units to connector
  for (auto &connector : component->connectors)
  {
    if (connector)
    {
      oms::ComRef connectorCref = connector->getName();
      std::string unitName = component->values.getUnitFromModeldescription(connectorCref);
      if (!unitName.empty())
        connector->connectorUnits[unitName] = component->values.modeldescriptionUnitDefinitions[unitName];

      // get enumerationTypes
      std::string enumType = component->values.getEnumerationTypeFromModeldescription(connectorCref);
      if (!enumType.empty())
        connector->enumerationName[connectorCref] = enumType;
    }
  }

  return component;
}

oms::Component* oms::ComponentFMU3ME::NewComponent(const pugi::xml_node& node, oms::System* parentSystem, const std::string& sspVersion, const Snapshot& snapshot, std::string variantName)
{
  ComRef cref = ComRef(node.attribute("name").as_string());
  std::string type = node.attribute("type").as_string();
  std::string source = node.attribute("source").as_string();

  if (type != "application/x-fmu-sharedlibrary" && !type.empty())
  {
    logError("Unexpected component type: " + type);
    return NULL;
  }

  oms::ComponentFMU3ME* component = dynamic_cast<oms::ComponentFMU3ME*>(oms::ComponentFMU3ME::NewComponent(cref, parentSystem, source));
  if (!component)
    return NULL;

  for (const auto& connector : component->connectors)
    if (connector)
      delete connector;
  component->connectors.clear();
  for(pugi::xml_node_iterator it = node.begin(); it != node.end(); ++it)
  {
    std::string name = it->name();
    if(name == oms::ssp::Draft20180219::ssd::connectors)
    {
      // get the ssdNode to parse UnitDefinitions in "SystemStructure.ssd"
      pugi::xml_node ssdNode = snapshot.getResourceNode(variantName);
      component->values.importUnitDefinitions(ssdNode);
      // import connectors
      for(pugi::xml_node_iterator itConnectors = (*it).begin(); itConnectors != (*it).end(); ++itConnectors)
      {
        component->connectors.push_back(oms::Connector::NewConnector(*itConnectors, sspVersion, component->getFullCref()));
        // set units to connector
        if ((*itConnectors).child(oms::ssp::Version1_0::ssc::real_type))
        {
          std::string unitName = (*itConnectors).child(oms::ssp::Version1_0::ssc::real_type).attribute("unit").as_string();
          if (!unitName.empty())
            component->connectors.back()->connectorUnits[unitName] = component->values.modeldescriptionUnitDefinitions[unitName];
        }
        // set enumeration definitions
        if ((*itConnectors).child(oms::ssp::Version1_0::ssc::enumeration_type))
        {
          std::string enumTypeName = (*itConnectors).child(oms::ssp::Version1_0::ssc::enumeration_type).attribute("name").as_string();
          if (!enumTypeName.empty())
            component->connectors.back()->enumerationName[component->connectors.back()->getName().c_str()] = enumTypeName;

          // give priority to enum definitions in ssd over modeldescription.xml
          component->values.importEnumerationDefinitions(ssdNode, enumTypeName);
        }
      }
    }
    else if(name == oms::ssp::Draft20180219::ssd::element_geometry)
    {
      oms::ssd::ElementGeometry geometry;
      geometry.importFromSSD(*it);
      component->setGeometry(geometry);
    }
    else if(name == oms::ssp::Version1_0::ssd::parameter_bindings)
    {
      // set parameter bindings associated with the component
      Values resources;
      std::string tempdir = parentSystem->getModel().getTempDirectory();
      resources.importFromSnapshot(*it, sspVersion, snapshot, variantName);
      component->values.parameterResources.push_back(resources);
    }
    else if(name == oms::ssp::Draft20180219::ssd::annotations)
    {
      // vendor annotations, e.g. the solver of OMSimulator 3, are not used
    }
    else if(name == oms::ssp::Version2_0::ssc::meta_data)
    {
      // meta data is not used
    }
    else
    {
      logError_WrongSchema(name);
      delete component;
      return NULL;
    }
  }

  component->connectors.push_back(NULL);
  component->element.setConnectors(&component->connectors[0]);

  return component;
}

oms_status_enu_t oms::ComponentFMU3ME::exportToSSD(pugi::xml_node& node, Snapshot& snapshot, std::string variantName) const
{
  node.append_attribute("name") = this->getCref().c_str();
  node.append_attribute("type") = "application/x-fmu-sharedlibrary";
  node.append_attribute("source") = getPath().c_str();

  if (element.getGeometry())
    element.getGeometry()->exportToSSD(node);

  if (connectors.size() > 1)
  {
    pugi::xml_node node_connectors = node.append_child(oms::ssp::Draft20180219::ssd::connectors);
    for (const auto& connector : connectors)
      if (connector)
        if (oms_status_ok != connector->exportToSSD(node_connectors))
          return oms_status_error;
  }

  // export ParameterBindings at component level
  values.exportParameterBindings(node, snapshot, variantName);

  return oms_status_ok;
}

void oms::ComponentFMU3ME::getFilteredUnitDefinitionsToSSD(std::map<std::string, std::map<std::string, std::string>>& unitDefinitions)
{
  // get units from connectors
  for (const auto &connector : connectors)
  {
    if (connector)
    {
      if (!connector->connectorUnits.empty())
      {
        for (auto &con : connector->connectorUnits)
        {
          auto unitvalue = unitDefinitions.find(con.first);
          if (unitvalue == unitDefinitions.end())
            unitDefinitions[con.first] = con.second;
        }
      }
    }
  }

  return values.getFilteredUnitDefinitionsToSSD(unitDefinitions);
}

void oms::ComponentFMU3ME::getFilteredEnumerationDefinitionsToSSD(std::map<std::string, std::map<std::string, std::string>>& enumerationDefinitions)
{
  return values.getFilteredEnumerationDefinitionsToSSD(enumerationDefinitions);
}

oms_status_enu_t oms::ComponentFMU3ME::exportToSSV(pugi::xml_node& ssvNode)
{
  return values.exportToSSV(ssvNode);
}

oms_status_enu_t oms::ComponentFMU3ME::exportToSSVTemplate(pugi::xml_node& ssvNode, Snapshot& snapshot)
{
  values.exportToSSVTemplate(ssvNode, getCref());
  values.exportUnitDefinitionsToSSVTemplate(snapshot, "template.ssv");
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::exportToSSMTemplate(pugi::xml_node& ssmNode)
{
  values.exportToSSMTemplate(ssmNode, getCref());
  return oms_status_ok;
}

void oms::ComponentFMU3ME::dumpInitialUnknowns()
{
  std::string str = "";
  int n=0;
  for (auto &v : allVariables)
  {
    if (v.isInitialUnknown())
    {
      n++;
      if (!str.empty())
        str += ", ";
      str += std::to_string(v.getIndex()+1) + ": " + std::string(v.getCref());
    }
  }
  logInfo("[" + std::string(getCref()) + ": " + getPath() + "] The FMU contains " + std::to_string(n) + " initial unknowns: " + str);
}

/**
 * \\brief The variable a ModelStructure dependency names.
 *
 * FMI 3.0 changed this from FMI 2.0: a `dependencies` list holds **value
 * references**, not one-based indices into the variable list. Reading them as
 * indices silently wires the dependency graph to the wrong variables, and fails
 * outright on value reference 0, which is a perfectly ordinary one.
 */
const oms::Variable* oms::ComponentFMU3ME::variableByFMI3ValueReference(unsigned int vr) const
{
  for (const auto& v : allVariables)
    if (v.getValueReferenceFMI3() == vr)
      return &v;
  return nullptr;
}

oms_status_enu_t oms::ComponentFMU3ME::initializeDependencyGraph_initialUnknowns()
{
  if (initialUnknownsGraph.getEdges().connections.size() > 0)
    return logError(std::string(getCref()) + ": " + getPath() + " is already initialized");

  //dumpInitialUnknowns();

  // Check if initial unknowns from modelDescription.xml are the same as in initialUnknownsGraph
  size_t N_ModelStructure = values.modelStructureInitialUnknowns.size();
  size_t N = initialUnknownsGraph.getNodes().size();

  bool badInitialUnknowns = false;

  std::unordered_set <unsigned int> setA_ModelStructure;
  for (const auto &it : values.modelStructureInitialUnknowns)
    setA_ModelStructure.insert(it.first);

  std::string missing_unknowns = "";
  for (auto &v : allVariables)
  {
    if (v.isInitialUnknown() && setA_ModelStructure.find(v.getValueReferenceFMI3()) == setA_ModelStructure.end())
    {
      badInitialUnknowns = true;
      missing_unknowns += "\n  * " + std::to_string(v.getValueReferenceFMI3()) + ": " + std::string(v.getCref()) + " is missing";
    }
  }

  for (const auto &it : values.modelStructureInitialUnknowns)
  {
    const Variable* var_oms = variableByFMI3ValueReference(it.first);
    if (!var_oms)
      return logError(std::string(getCref()) + ": " + getPath() + ": invalid modelDescription.xml: <InitialUnknown valueReference=\"" + std::to_string(it.first) + "\"> does not refer to a variable");
    if (!var_oms->isInitialUnknown())
    {
      missing_unknowns += "\n  * " + std::to_string(it.first) + ": " + std::string(var_oms->getCref()) + " is wrongly listed";
      badInitialUnknowns = true;
    }
  }


  if (badInitialUnknowns && !Flags::IgnoreInitialUnknowns() && N_ModelStructure > 0)
    logWarning("[" + std::string(getCref()) + ": " + getPath() + "] The FMU lists " + std::to_string(N_ModelStructure) + " initial unknowns and exposes " + std::to_string(N) + " initial unknowns." + missing_unknowns);

  if (badInitialUnknowns)
  {
    if(!Flags::IgnoreInitialUnknowns() && N_ModelStructure > 0)
      logInfo("[" + std::string(getCref()) + ": " + getPath() + "] The FMU contains bad initial unknowns. This might cause problems, e.g. wrong simulation results.");
    else
    {
      if (N_ModelStructure > 0)
        logWarning("[" + std::string(getCref()) + ": " + getPath() + "] The dependencies of the initial unknowns defined in the FMU are ignored because the flag --ignoreInitialUnknowns is active. Instead, all the initial unknowns will depend on all inputs.");
      for (int i=0; i < N; i++)
      {
        logDebug(std::string(getCref()) + ": " + getPath() + " initial unknown " + std::string(initialUnknownsGraph.getNodes()[i]) + " depends on all inputs");
        for (const auto& j : inputs)
          initialUnknownsGraph.addEdge(allVariables[j].makeConnector(this->getFullCref()), initialUnknownsGraph.getNodes()[i]);
      }
      return oms_status_ok;
    }
  }

  // get the initial unknowns dependencies
  for (const auto &it : values.modelStructureInitialUnknowns)
  {
    const Connector unknown = variableByFMI3ValueReference(it.first)->makeConnector(this->getFullCref());
    //std::cout << "\nInitialUnknowns dependencies: " << it.first << "===>" << it.second.size() << "==>" << values.modelStructureInitialUnknownsDependencyExist[it.first];
    // no dependencies
    if (it.second.empty() && values.modelStructureInitialUnknownsDependencyExist[it.first])
      logDebug(std::string(getCref()) + ": " + getPath() + " initial unknown " + std::string(unknown) + " has no dependencies");

    // dependency attribute not provided in modeldescription.xml, all output depends on all inputs
    else if (it.second.empty() && !values.modelStructureInitialUnknownsDependencyExist[it.first])
    {
      logDebug(std::string(getCref()) + ": " + getPath() + " initial unknown " + std::string(unknown) + " depends on all inputs");
      for (const auto& j : inputs)
        initialUnknownsGraph.addEdge(allVariables[j].makeConnector(this->getFullCref()), unknown);
    }
    else
    {
      //dependency exist
      for (const auto &vr : it.second)
      {
        const Variable* dependency = variableByFMI3ValueReference(vr);
        if (!dependency)
        {
          logWarning("Initial unknown " + std::string(unknown) + " has a dependency on value reference " + std::to_string(vr) + " which couldn't be resolved");
          return logError(std::string(getCref()) + ": Erroneous initial unknowns detected in modelDescription.xml\nUse flag --ignoreInitialUnknowns=true to ignore all initial unknowns, but this can cause inflated loop size.");
        }
        logDebug(std::string(getCref()) + ": " + getPath() + " initial unknown " + std::string(unknown) + " depends on " + std::string(*dependency));
        initialUnknownsGraph.addEdge(dependency->makeConnector(this->getFullCref()), unknown);
      }
    }
  }

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::initializeDependencyGraph_outputs()
{
  if (outputsGraph.getEdges().connections.size() > 0)
  {
    logError(std::string(getCref()) + ": " + getPath() + " is already initialized.");
    return oms_status_error;
  }

  // if (!startIndex)
  // {
  //   logDebug(std::string(getCref()) + ": " + getPath() + " no dependencies");
  //   return oms_status_ok;
  // }

  // get the output dependencies
  for (const auto &it : values.modelStructureOutputs)
  {
    const Variable* outputVar = variableByFMI3ValueReference(it.first);
    if (!outputVar || !outputVar->isOutput())
      return logError(std::string(getCref()) + ": " + getPath() + ": invalid modelDescription.xml: <Output valueReference=\"" + std::to_string(it.first) + "\"> does not refer to an output variable");
    const Variable& output = *outputVar;
    // no dependencies
    if (it.second.empty() && values.modelStructureOutputDependencyExist[it.first])
    {
      logDebug(std::string(getCref()) + ": " + getPath() + " output " + std::string(output) + " has no dependencies");
    }
    // dependency attribute not provided in modeldescription.xml, all output depends on all inputs
    else if (it.second.empty() && !values.modelStructureOutputDependencyExist[it.first])
    {
      logDebug(std::string(getCref()) + ": " + getPath() + " output " + std::string(output) + " depends on all");
      for (const auto& j : inputs)
        outputsGraph.addEdge(allVariables[j].makeConnector(this->getFullCref()), output.makeConnector(this->getFullCref()));
    }
    else
    {
      for (const auto &vr : it.second)
      {
        const Variable* dependency = variableByFMI3ValueReference(vr);
        if (!dependency)
        {
          logWarning("Output " + std::string(output) + " has a dependency on value reference " + std::to_string(vr) + " which couldn't be resolved");
          return logError(std::string(getCref()) + ": erroneous dependencies detected in modelDescription.xml");
        }
        logDebug(std::string(getCref()) + ": " + getPath() + " output " + std::string(output) + " depends on " + std::string(*dependency));
        outputsGraph.addEdge(dependency->makeConnector(this->getFullCref()), output.makeConnector(this->getFullCref()));
      }
    }
  }

  return oms_status_ok;
}


oms_status_enu_t oms::ComponentFMU3ME::instantiate()
{
  instance = fmi3_instantiateModelExchange(fmu, fmi3False, fmi3True, NULL, omsfmi3logger);
  if (!instance)
  {
    logInfo("fmi3Instantiate() failed");
    exit(1);
  }

  // fmi-ls-dae: the switch is a structural parameter, so Configuration Mode is
  // where it goes — before the start values and before initialization. An FMU
  // that declares a DAE formulation is used as one: its residuals are what it
  // has, and its ODE face need not even be implemented.
  if (lsDae.isValid() && oms_status_ok != enableDaeMode())
    return oms_status_error;

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::enterInitialization()
{
  // set start values from local resources
  if (values.hasResources())
  {
    for (const auto &it : values.parameterResources)
    {
      for (const auto &res : it.allresources)
      {
        if (res.second.linkResources) // set values only if resources are linked in ssd
          setResourcesHelper1(res.second);
      }
    }
    /*
      check for parameter entry at system level and override the start values if exist,
      as system level parameter has highest priority, this is done after checking for
      local resources because it is possible some parameters have local entry and other
      parameters have top level system entry
    */
    if (getParentSystem() && getParentSystem()->getValues().hasResources())
      setResourcesHelper2(getParentSystem()->getValues());
  }
  // set start values from root resources
  else if (getParentSystem() && getParentSystem()->getValues().hasResources())
  {
    setResourcesHelper2(getParentSystem()->getValues());
  }
  // set start values from top level root resources
  else if (getParentSystem()->getParentSystem() && getParentSystem()->getParentSystem()->getValues().hasResources())
  {
    setResourcesHelper2(getParentSystem()->getParentSystem()->getValues());
  }
  // set start values from inline resources
  else
  {
    setResourcesHelper1(values);
  }

  // enterInitialization
  const double& startTime = getModel().getStartTime();

  double relativeTolerance = 0.0;
  getParentSystem()->getTolerance(&relativeTolerance);

  fmi3Status status_ = fmi3_enterInitializationMode(instance, fmi3False, relativeTolerance, startTime, fmi3False, getModel().getStopTime());

  if (fmi3OK != status_) return logError_FMUCall("fmi3_enterInitializationMode", this);

  newDiscreteStatesNeeded = fmi3False;
  terminateSimulation = fmi3False;
  nominalsOfContinuousStatesChanged = fmi3False;
  valuesOfContinuousStatesChanged = fmi3True;
  nextEventTimeDefined = fmi3False;
  nextEventTime = -0.0;

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::setResourcesHelper1(Values values)
{
  for (const auto &v : values.booleanStartValues)
  {
    oms::ComRef cref = getValidCref(v.first);
    if (oms_status_ok != setBoolean(cref, v.second))
      return logError("Failed to set start value for " + std::string(v.first));
  }
  for (const auto &v : values.integerStartValues)
  {
    oms::ComRef cref = getValidCref(v.first);
    if (oms_status_ok != setInteger(cref, v.second))
      return logError("Failed to set start value for " + std::string(v.first));
  }
  for (const auto &v : values.realStartValues)
  {
    oms::ComRef cref = getValidCref(v.first);
    if (oms_status_ok != setReal(cref, v.second))
      return logError("Failed to set start value for " + std::string(v.first));
  }
  for (const auto &v : values.stringStartValues)
  {
    oms::ComRef cref = getValidCref(v.first);
    if (oms_status_ok != setString(cref, v.second))
      return logError("Failed to set start value for " + std::string(v.first));
  }

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::setResourcesHelper2(Values values)
{
  for (const auto &it : values.parameterResources)
  {
    for (const auto &res : it.allresources)
    {
      for (const auto &v : res.second.booleanStartValues)
      {
        if (res.second.linkResources) // set values only if resources are linked in ssd
        {
          oms::ComRef tail(v.first);
          oms::ComRef head = tail.pop_front();
          if (head == getCref())
          {
            if (oms_status_ok != setBoolean(tail, v.second))
              return logError("Failed to set start value for " + std::string(v.first));
          }
        }
      }
      for (const auto &v : res.second.integerStartValues)
      {
        if (res.second.linkResources) // set values only if resources are linked in ssd
        {
          oms::ComRef tail(v.first);
          oms::ComRef head = tail.pop_front();
          if (head == getCref())
          {
            if (oms_status_ok != setInteger(tail, v.second))
              return logError("Failed to set start value for " + std::string(v.first));
          }
        }
      }
      for (const auto &v : res.second.realStartValues)
      {
        if (res.second.linkResources) // set values only if resources are linked in ssd
        {
          oms::ComRef tail(v.first);
          oms::ComRef head = tail.pop_front();
          if (head == getCref())
          {
            if (oms_status_ok != setReal(tail, v.second))
              return logError("Failed to set start value for " + std::string(v.first));
          }
        }
      }
      for (const auto &v : res.second.stringStartValues)
      {
        if (res.second.linkResources) // set values only if resources are linked in ssd
        {
          oms::ComRef tail(v.first);
          oms::ComRef head = tail.pop_front();
          if (head == getCref())
          {
            if (oms_status_ok != setString(tail, v.second))
              return logError("Failed to set start value for " + std::string(v.first));
          }
        }
      }
    }
  }

  return oms_status_ok;
}

/*
 * function which returns validCrefs
 * (e.g) add.P => P
 * (e.g) chassis.C.mChassis => C.mChassis
 * inline parameters should be returned as default value (e.g.) P => P or C.mChassis => C.mChassis
 */
oms::ComRef oms::ComponentFMU3ME::getValidCref(ComRef cref)
{
  oms::ComRef tail(cref);
  oms::ComRef head = tail.pop_front();

  if (tail.isEmpty() || head != getCref()) // check for inline parameter crefs, (e.g.) P => P or C.mChassis => C.mChassis
    tail = cref;
  return tail;
}

oms_status_enu_t oms::ComponentFMU3ME::doEventIteration()
{
  const int maxIterations = Flags::MaxEventIteration();
  int iterations = 0;

  CallClock callClock(clock);
  fmi3Status fmistatus;
  newDiscreteStatesNeeded = fmi3True;
  terminateSimulation = fmi3False;
  while (newDiscreteStatesNeeded && !terminateSimulation)
  {
    fmistatus = fmi3_updateDiscreteStates(instance,
                                          &newDiscreteStatesNeeded,
                                          &terminateSimulation,
                                          &nominalsOfContinuousStatesChanged,
                                          &valuesOfContinuousStatesChanged,
                                          &nextEventTimeDefined,
                                          &nextEventTime);
    if (fmi3OK != fmistatus) return logError_FMUCall("fmi3_updateDiscreteStates", this);

    if (++iterations >= maxIterations)
      return logError("Event iteration reached max number of iterations (" + std::to_string(maxIterations) + ") for FMU " + std::string(getCref()));
  }
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::newResources(const std::string& ssvFilename, const std::string& ssmFilename, bool externalResources)
{
  Values resources;
  if (externalResources) // check of external resources and override the start values with new references
  {
    Snapshot snapshot;
    snapshot.importResourceFile(ssvFilename, getModel().getTempDirectory() + "/resources");

    // import ssm file, if provided
    if (!ssmFilename.empty())
      snapshot.importResourceFile(ssmFilename, getModel().getTempDirectory() + "/resources");

    if (oms_status_ok != resources.importFromSnapshot(snapshot, ssvFilename, ssmFilename))
      return logError("referenceResources failed for \"" + std::string(getFullCref()) + ":" + ssvFilename + "\"");
  }

  if (!values.hasResources())
  {
    if(!ssmFilename.empty())
      resources.ssmFile = "resources/" + ssmFilename;
    // copy modeldescriptionVariableUnits to ssv resources which will be used to export units
    resources.modelDescriptionVariableUnits = values.modelDescriptionVariableUnits;
    // copy modeldescriptionVariableUnitDefinitions to ssv resources which will be used to export unit definitions
    resources.modeldescriptionUnitDefinitions = values.modeldescriptionUnitDefinitions;
    resources.allresources["resources/" + ssvFilename] = resources;
    values.parameterResources.push_back(resources);
  }
  else
  {
    // generate empty ssv file, if more resources are added to same level
    if(!ssmFilename.empty())
      resources.ssmFile = "resources/" + ssmFilename;
    // copy modeldescriptionVariableUnits to ssv resources which will be used to export units
    resources.modelDescriptionVariableUnits = values.modelDescriptionVariableUnits;
    values.parameterResources[0].allresources["resources/" + ssvFilename] = resources;
  }

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::deleteReferencesInSSD(const std::string& filename)
{
  if (values.hasResources())
    return values.deleteReferencesInSSD(filename);

  return oms_status_error;
}

oms_status_enu_t oms::ComponentFMU3ME::deleteResourcesInSSP(const std::string& filename)
{
  if (values.hasResources())
    return values.deleteResourcesInSSP(filename);

  return oms_status_error;
}

oms_status_enu_t oms::ComponentFMU3ME::initialize()
{
  clock.reset();
  CallClock callClock(clock);

  fmi3Status fmistatus;

  // exitInitialization
  fmistatus = fmi3_exitInitializationMode(instance);
  if (fmi3OK != fmistatus) return logError_FMUCall("fmi3_exitInitializationMode", this);

  // get number of continuous state after initialize
  fmistatus = fmi3_getNumberOfContinuousStates(instance, &nContinuousStates);
  if (fmi3OK != fmistatus) return logError_FMUCall("fmi3_getNumberOfContinuousStates", this);

  // get number of event indicators after initialize
  fmistatus = fmi3_getNumberOfEventIndicators(instance, &nEventIndicators);
  if (fmi3OK != fmistatus) return logError_FMUCall("fmi3_getNumberOfEventIndicators", this);

  // fmi-ls-dae: now that the state count is known, the DAE system can be checked
  if (oms_status_ok != validateDaeMode())
    return oms_status_error;

  // fmi3_exitInitialization_mode leaves FMU in event mode
  if (oms_status_ok != doEventIteration())
    return oms_status_error;

  fmistatus = fmi3_enterContinuousTimeMode(instance);
  if (fmi3OK != fmistatus) return logError_FMUCall("fmi3_enterContinuousTimeMode", this);
  continuousTimeMode = true;

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::terminate()
{
  continuousTimeMode = false;
  deferredInputs.clear();

  if (!instance)
    return oms_status_ok;

  // fmi3Terminate is not allowed before the end of the initialization
  fmi3Status fmistatus = fmi3OK;
  if (getModel().validState(oms_modelState_simulation))
    fmistatus = fmi3_terminate(instance);

  fmi3_freeInstance(instance);
  instance = NULL;

  if (fmi3OK != fmistatus)
    return logError_Termination(getCref());

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::reset()
{
  continuousTimeMode = false;
  deferredInputs.clear();

  fmi3Status fmistatus = fmi3_reset(instance);
  if (fmi3OK != fmistatus)
    return logError_ResetFailed(getCref());

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::getBoolean(const fmi3ValueReference& vr, bool& value)
{
  CallClock callClock(clock);

  if (fmi3OK != fmi3_getBoolean(instance, &vr, 1, &value, 1))
    return oms_status_error;

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::getBoolean(const ComRef& cref, bool& value)
{
  CallClock callClock(clock);

  if (getModel().validState(oms_modelState_virgin|oms_modelState_instantiated))
  {
    // check for start values exist, priority over modeldescription.xml start values
    if (values.hasResources())  // search in local resources
    {
      if (oms_status_ok == values.getBooleanResources(cref, value, false, oms_modelState_virgin))
      {
        return oms_status_ok;
      }
      // search in modelDescription.xml
      else if (oms_status_ok == values.getBooleanFromModeldescription(cref, value))
      {
        return oms_status_ok;
      }

      return startValueNotAvailable(cref, value);
    }
    else if (getParentSystem() && getParentSystem()->getValues().hasResources())  // search in root resources
    {
      if (oms_status_ok == getParentSystem()->getValues().getBooleanResources(getCref()+cref, value, false, oms_modelState_virgin))
      {
        return oms_status_ok;
      }
      // search in modelDescription.xml
      else if(oms_status_ok == values.getBooleanFromModeldescription(cref, value))
      {
        return oms_status_ok;
      }

      return startValueNotAvailable(cref, value);
    }
    else if (getParentSystem()->getParentSystem() && getParentSystem()->getParentSystem()->getValues().hasResources())  // search in top level root resources
    {
      if (oms_status_ok == getParentSystem()->getParentSystem()->getValues().getBooleanResources(getCref()+cref, value, false, oms_modelState_virgin))
      {
        return oms_status_ok;
      }
      // search in modelDescription.xml
      else if(oms_status_ok == values.getBooleanFromModeldescription(cref, value))
      {
        return oms_status_ok;
      }

      return startValueNotAvailable(cref, value);
    }
    else // search inline
    {
      // check for start values exist, priority over modeldescription.xml start values
      if (oms_status_ok == values.getBoolean(cref, value))
      {
        return oms_status_ok;
      }
      else if (oms_status_ok == values.getBooleanFromModeldescription(cref, value))
      {
        return oms_status_ok;
      }
      return startValueNotAvailable(cref, value, false);
    }
  }

  int j=-1;
  for (size_t i = 0; i < allVariables.size(); i++)
  {
    if (allVariables[i].getCref() == cref && allVariables[i].isTypeBoolean())
    {
      j = i;
      break;
    }
  }

  if (!fmu || j < 0)
    return logError_UnknownSignal(getFullCref() + cref);

  fmi3ValueReference vr = allVariables[j].getValueReferenceFMI3();
  return getBoolean(vr, value);
}

oms_status_enu_t oms::ComponentFMU3ME::getInteger(const fmi3ValueReference& vr, int& value, oms_signal_numeric_type_enu_t numericType)
{
  CallClock callClock(clock);

  switch (numericType)
  {
    case oms_signal_numeric_type_INT64:
    {
      int64_t v64;
      if (fmi3OK != fmi3_getInt64(instance, &vr, 1, &v64, 1))
        return oms_status_error;
      if (v64 < INT_MIN || v64 > INT_MAX)
        return oms_status_error; // out of int range
      value = static_cast<int>(v64);
      break;
    }
    case oms_signal_numeric_type_INT32:
    {
      int32_t v32;
      if (fmi3OK != fmi3_getInt32(instance, &vr, 1, &v32, 1))
        return oms_status_error;
      value = static_cast<int>(v32); // safe
      break;
    }
    case oms_signal_numeric_type_INT16:
    {
      int16_t v16;
      if (fmi3OK != fmi3_getInt16(instance, &vr, 1, &v16, 1))
        return oms_status_error;
      value = static_cast<int>(v16); // safe
      break;
    }
    case oms_signal_numeric_type_INT8:
    {
      int8_t v8;
      if (fmi3OK != fmi3_getInt8(instance, &vr, 1, &v8, 1))
        return oms_status_error;
      value = static_cast<int>(v8); // safe
      break;
    }
    case oms_signal_numeric_type_UINT64:
    {
      uint64_t vU64;
      if (fmi3OK != fmi3_getUInt64(instance, &vr, 1, &vU64, 1))
        return oms_status_error;
      if (vU64 > static_cast<uint64_t>(INT_MAX))
        return oms_status_error; // cannot fit in int
      value = static_cast<int>(vU64);
      break;
    }
    case oms_signal_numeric_type_UINT32:
    {
      uint32_t vU32;
      if (fmi3OK != fmi3_getUInt32(instance, &vr, 1, &vU32, 1))
        return oms_status_error;
      if (vU32 > static_cast<uint32_t>(INT_MAX))
        return oms_status_error; // cannot fit in int
      value = static_cast<int>(vU32);
      break;
    }
    case oms_signal_numeric_type_UINT16:
    {
      uint16_t vU16;
      if (fmi3OK != fmi3_getUInt16(instance, &vr, 1, &vU16, 1))
        return oms_status_error;
      value = static_cast<int>(vU16); // safe
      break;
    }
    case oms_signal_numeric_type_UINT8:
    {
      uint8_t vU8;
      if (fmi3OK != fmi3_getUInt8(instance, &vr, 1, &vU8, 1))
        return oms_status_error;
      value = static_cast<int>(vU8); // safe
      break;
    }
    default:
      return logError("Unsupported Numeric Type for var");
  }
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::setTime(double time)
{
  fmi3Status fmistatus = fmi3_setTime(instance, time);
  if (fmi3OK != fmistatus)
    return logError_FMUCall("fmi3_setTime", this);
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::getInteger(const ComRef& cref, int& value)
{
  CallClock callClock(clock);

  if (getModel().validState(oms_modelState_virgin|oms_modelState_instantiated))
  {
    // check for start values exist, priority over modeldescription.xml start values
    if (values.hasResources())  // search in local resources
    {
      if (oms_status_ok == values.getIntegerResources(cref, value, false, oms_modelState_virgin))
      {
        return oms_status_ok;
      }
      // search in modelDescription.xml
      else if (oms_status_ok == values.getIntegerFromModeldescription(cref, value))
      {
        return oms_status_ok;
      }

      return startValueNotAvailable(cref, value);
    }
    else if (getParentSystem() && getParentSystem()->getValues().hasResources())  // search in root resources
    {
      if (oms_status_ok == getParentSystem()->getValues().getIntegerResources(getCref()+cref, value, false, oms_modelState_virgin))
      {
        return oms_status_ok;
      }
      // search in modelDescription.xml
      else if(oms_status_ok == values.getIntegerFromModeldescription(cref, value))
      {
        return oms_status_ok;
      }

      return startValueNotAvailable(cref, value);
    }
    else if (getParentSystem()->getParentSystem() && getParentSystem()->getParentSystem()->getValues().hasResources())  // search in top level root resources
    {
      if (oms_status_ok == getParentSystem()->getParentSystem()->getValues().getIntegerResources(getCref()+cref, value, false, oms_modelState_virgin))
      {
        return oms_status_ok;
      }
      // search in modelDescription.xml
      else if(oms_status_ok == values.getIntegerFromModeldescription(cref, value))
      {
        return oms_status_ok;
      }

      return startValueNotAvailable(cref, value);
    }
    else // search inline
    {
      // check for start values exist, priority over modeldescription.xml start values
      if (oms_status_ok == values.getInteger(cref, value))
      {
        return oms_status_ok;
      }
      else if (oms_status_ok == values.getIntegerFromModeldescription(cref, value))
      {
        return oms_status_ok;
      }
      return startValueNotAvailable(cref, value, false);
    }
  }

  int j=-1;
  for (size_t i = 0; i < allVariables.size(); i++)
  {
    if (allVariables[i].getCref() == cref && allVariables[i].isTypeInteger())
    {
      j = i;
      break;
    }
  }

  if (!fmu || j < 0)
    return logError_UnknownSignal(getFullCref() + cref);

  fmi3ValueReference vr = allVariables[j].getValueReferenceFMI3();
  return getInteger(vr, value, allVariables[j].getNumericType());
}

oms::Variable* oms::ComponentFMU3ME::getVariable(const ComRef& cref)
{
  CallClock callClock(clock);
  for (size_t i=0; i < allVariables.size(); i++)
    if (allVariables[i].getCref() == cref)
      return &allVariables[i];

  logError_UnknownSignal(getFullCref() + cref);
  return NULL;
}

oms_status_enu_t oms::ComponentFMU3ME::getReal(const fmi3ValueReference& vr, double& value, oms_signal_numeric_type_enu_t numericType)
{
  CallClock callClock(clock);

  switch (numericType)
  {
    case oms_signal_numeric_type_FLOAT64:
    {
      if (fmi3OK != fmi3_getFloat64(instance, &vr, 1, &value, 1))
        return oms_status_error;
      break;
    }
    case oms_signal_numeric_type_FLOAT32:
    {
      float value_;
      if (fmi3OK != fmi3_getFloat32(instance, &vr, 1, &value_, 1))
        return oms_status_error;
      // Convert the float to double and assign to 'value'
      value = static_cast<double>(value_);
      break;
    }
    default:
      return logError("UnSupported Numeric Type:");
  }

  if (std::isnan(value))
    return logError("getReal returned NAN");
  if (std::isinf(value))
    return logError("getReal returned +/-inf");

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::getReal(const ComRef& cref, double& value)
{
  CallClock callClock(clock);

  if (getModel().validState(oms_modelState_virgin|oms_modelState_instantiated))
  {
    // check for start values exist, priority over modeldescription.xml start values
    if (values.hasResources())  // search in local resources
    {
      if (oms_status_ok == values.getRealResources(cref, value, false, oms_modelState_virgin))
      {
        return oms_status_ok;
      }
      // search in modelDescription.xml
      else if (oms_status_ok == values.getRealFromModeldescription(cref, value))
      {
        return oms_status_ok;
      }

      return startValueNotAvailable(cref, value);
    }
    else if (getParentSystem() && getParentSystem()->getValues().hasResources())  // search in root resources
    {
      if (oms_status_ok == getParentSystem()->getValues().getRealResources(getCref()+cref, value, false, oms_modelState_virgin))
      {
        return oms_status_ok;
      }
      // search in modelDescription.xml
      else if(oms_status_ok == values.getRealFromModeldescription(cref, value))
      {
        return oms_status_ok;
      }

      return startValueNotAvailable(cref, value);
    }
    else if (getParentSystem()->getParentSystem() && getParentSystem()->getParentSystem()->getValues().hasResources())  // search in top level root resources
    {
      if (oms_status_ok == getParentSystem()->getParentSystem()->getValues().getRealResources(getCref()+cref, value, false, oms_modelState_virgin))
      {
        return oms_status_ok;
      }
      // search in modelDescription.xml
      else if(oms_status_ok == values.getRealFromModeldescription(cref, value))
      {
        return oms_status_ok;
      }

      return startValueNotAvailable(cref, value);
    }
    else // search inline
    {
      // check for start values exist, priority over modeldescription.xml start values
      if (oms_status_ok == values.getReal(cref, value))
      {
        return oms_status_ok;
      }
      else if (oms_status_ok == values.getRealFromModeldescription(cref, value))
      {
        return oms_status_ok;
      }
      return startValueNotAvailable(cref, value, false);
    }
  }

  int j=-1;
  for (size_t i = 0; i < allVariables.size(); i++)
  {
    if (allVariables[i].getCref() == cref && allVariables[i].isTypeReal())
    {
      j = i;
      break;
    }
  }

  if (!fmu || j < 0)
    return logError_UnknownSignal(getFullCref() + cref);

  fmi3ValueReference vr = allVariables[j].getValueReferenceFMI3();
  return getReal(vr, value, allVariables[j].getNumericType());
}

oms_status_enu_t oms::ComponentFMU3ME::getString(const fmi3ValueReference& vr, std::string& value)
{
  CallClock callClock(clock);
  fmi3String str;
  if (fmi3OK != fmi3_getString(instance, &vr, 1, &str, 1))
    return oms_status_error;

  value = std::string(str);

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::getString(const ComRef& cref, std::string& value)
{
  CallClock callClock(clock);

  if (getModel().validState(oms_modelState_virgin|oms_modelState_instantiated))
  {
    // check for start values exist, priority over modeldescription.xml start values
    if (values.hasResources())  // search in local resources
    {
      if (oms_status_ok == values.getStringResources(cref, value, false, oms_modelState_virgin))
      {
        return oms_status_ok;
      }
      // search in modelDescription.xml
      else if (oms_status_ok == values.getStringFromModeldescription(cref, value))
      {
        return oms_status_ok;
      }

      return startValueNotAvailable(cref, value);
    }
    else if (getParentSystem() && getParentSystem()->getValues().hasResources())  // search in root resources
    {
      if (oms_status_ok == getParentSystem()->getValues().getStringResources(getCref()+cref, value, false, oms_modelState_virgin))
      {
        return oms_status_ok;
      }
      // search in modelDescription.xml
      else if(oms_status_ok == values.getStringFromModeldescription(cref, value))
      {
        return oms_status_ok;
      }

      return startValueNotAvailable(cref, value);
    }
    else if (getParentSystem()->getParentSystem() && getParentSystem()->getParentSystem()->getValues().hasResources())  // search in top level root resources
    {
      if (oms_status_ok == getParentSystem()->getParentSystem()->getValues().getStringResources(getCref()+cref, value, false, oms_modelState_virgin))
      {
        return oms_status_ok;
      }
      // search in modelDescription.xml
      else if(oms_status_ok == values.getStringFromModeldescription(cref, value))
      {
        return oms_status_ok;
      }

      return startValueNotAvailable(cref, value);
    }
    else // search inline
    {
      // check for start values exist, priority over modeldescription.xml start values
      if (oms_status_ok == values.getString(cref, value))
      {
        return oms_status_ok;
      }
      else if (oms_status_ok == values.getStringFromModeldescription(cref, value))
      {
        return oms_status_ok;
      }
      return startValueNotAvailable(cref, value, false);
    }
  }

  int j=-1;
  for (size_t i = 0; i < allVariables.size(); i++)
  {
    if (allVariables[i].getCref() == cref && allVariables[i].isTypeString())
    {
      j = i;
      break;
    }
  }

  if (!fmu || j < 0)
    return logError_UnknownSignal(getFullCref() + cref);

  fmi3ValueReference vr = allVariables[j].getValueReferenceFMI3();
  return getString(vr, value);
}

oms_status_enu_t oms::ComponentFMU3ME::getDirectionalDerivative(const ComRef& unknownCref, const ComRef& knownCref, double &value)
{
  if (!getModel().validState(oms_modelState_instantiated | oms_modelState_initialization | oms_modelState_simulation))
    return logError_ModelInWrongState(getModel().getCref());

  if (!getFMUInfo()->getProvidesDirectionalDerivative())
    return logError("FMU \"" + std::string(getFullCref()) + "\" doesn't support directional derivatives (providesDirectionalDerivative = false in modelDescription.xml)");

  int j = -1;
  for (size_t i = 0; i < allVariables.size(); i++)
  {
    if (allVariables[i].getCref() == unknownCref && allVariables[i].isTypeReal())
    {
      j = i;
      break;
    }
  }

  // check for knownIndex, if provided
  int knownIndex = -1;
  if (!knownCref.isEmpty())
  {
    for (size_t i = 0; i < allVariables.size(); i++)
    {
      if (allVariables[i].getCref() == knownCref && allVariables[i].isTypeReal())
      {
        knownIndex = i;
        break;
      }
    }
  }

  if (!fmu || j < 0)
    return logError_UnknownSignal(getFullCref() + unknownCref);

  if (oms_modelState_instantiated == getModel().getModelState() || oms_modelState_initialization == getModel().getModelState())
  {
    // check index exist in ModelStructure inititalUnknowns
    auto index = values.modelStructureInitialUnknowns.find(allVariables[j].getValueReferenceFMI3());
    if (index == values.modelStructureInitialUnknowns.end())
      return logError("Signal \"" + std::string(getFullCref() + unknownCref) + "\" could not be resolved to <InitialUnknown> in <ModelStructure>");

    getDirectionalDerivativeHeper(j, knownIndex, index->second, value);
  }

  if (oms_modelState_simulation == getModel().getModelState())
  {
    if (!allVariables[j].isOutput() && !allVariables[j].isState() && !allVariables[j].isDer())
      return logError("Signal \"" + std::string(getFullCref() + unknownCref) + "\" could not be resolved to an output or state or derivates after initalization");

    // <Outputs>
    if (allVariables[j].isOutput())
    {
      // check index exist in ModelStructure inititalUnknowns
      auto index = values.modelStructureOutputs.find(allVariables[j].getValueReferenceFMI3());
      if (index == values.modelStructureOutputs.end())
        return logError("Signal \"" + std::string(getFullCref() + unknownCref) + "\" could not be resolved to <Output> in <ModelStructure>");

      getDirectionalDerivativeHeper(j, knownIndex, index->second, value);
    }

    // <Derivatives>
    if (allVariables[j].isState() || allVariables[j].isDer())
    {
      // check index exist in ModelStructure inititalUnknowns
      auto index = values.modelStructureDerivatives.find(allVariables[j].getValueReferenceFMI3());
      if (index == values.modelStructureDerivatives.end())
        return logError("Signal \"" + std::string(getFullCref() + unknownCref) + "\" could not be resolved to <ContinuousStateDerivative> in <ModelStructure>");

      getDirectionalDerivativeHeper(j, knownIndex, index->second, value);
    }
  }

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::getDirectionalDerivativeHeper(const int unknownIndex, const int knownIndex, const std::vector<int> &dependencyList, double &value)
{
  fmi3ValueReference vr_unknown = allVariables[unknownIndex].getValueReferenceFMI3();
  fmi3ValueReference *vr_known = (fmi3ValueReference *)calloc(dependencyList.size(), sizeof(fmi3ValueReference));
  fmi3Float64 *dvknown = (fmi3Float64 *)calloc(dependencyList.size(), sizeof(fmi3Float64));

  for (int i = 0; i < dependencyList.size(); i++)
  {
    vr_known[i] = dependencyList[i];

    // The knownIndex is < 0 if not specified. In this case, we
    // calculate the sum of the row, which means we set all seed
    // values to 1.0. Otherwise we just set the explicitly provided
    // element to 1.0.
    if (knownIndex < 0 || (dependencyList[i] == allVariables[knownIndex].getValueReferenceFMI3()))
      dvknown[i] = 1.0;
    else
      dvknown[i] = 0.0;
  }

  // One unknown → one sensitivity output
  fmi3Float64 sensitivity = 0.0;

  fmi3_getDirectionalDerivative(instance, &vr_unknown, 1, vr_known, dependencyList.size(), dvknown, dependencyList.size(), &sensitivity, 1);
  value = sensitivity;

  free(vr_known);
  free(dvknown);

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::setBoolean(const ComRef& cref, bool value)
{
  CallClock callClock(clock);
  int j=-1;
  for (size_t i = 0; i < allVariables.size(); i++)
  {
    if (allVariables[i].getCref() == cref && allVariables[i].isTypeBoolean())
    {
      j = i;
      break;
    }
  }

  if (!fmu || j < 0)
    return logError_UnknownSignal(getFullCref() + cref);

  if (getModel().validState(oms_modelState_virgin|oms_modelState_instantiated))
  {
    // update start values in top level Modeldescription.xml to be exported in ssv templates
    values.updateModelDescriptionBooleanStartValue(cref, value);
    // check for local resources available
    if (values.hasResources())
    {
      return values.setBooleanResources(cref, value, getFullCref(), false, oms_modelState_virgin);
    }
    // check for resources in root
    else if (getParentSystem() && getParentSystem()->getValues().hasResources())
    {
      return getParentSystem()->getValues().setBooleanResources(getCref()+cref, value, getParentSystem()->getFullCref(), false, oms_modelState_virgin);
    }
    // check for resources in top level root
    else if (getParentSystem()->getParentSystem() && getParentSystem()->getParentSystem()->getValues().hasResources())
    {
      return getParentSystem()->getParentSystem()->getValues().setBooleanResources(getCref()+cref, value, getParentSystem()->getParentSystem()->getFullCref(), false, oms_modelState_virgin);
    }
    else
    {
      //inline parameter settings
      values.setBoolean(cref, value);
    }
  }
  else
  {
    if (continuousTimeMode && allVariables[j].isInput() && allVariables[j].isDiscrete())
      return deferInput(cref, allVariables[j].getType(), value ? 1.0 : 0.0);

    fmi3ValueReference vr = allVariables[j].getValueReferenceFMI3();
    if (fmi3OK != fmi3_setBoolean(instance, &vr, 1, &value, 1))
      return oms_status_error;
  }

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::setInteger(const ComRef& cref, int value)
{
  CallClock callClock(clock);
  int j=-1;
  for (size_t i = 0; i < allVariables.size(); i++)
  {
    if (allVariables[i].getCref() == cref && allVariables[i].isTypeInteger())
    {
      j = i;
      break;
    }
  }

  if (!fmu || j < 0)
    return logError_UnknownSignal(getFullCref() + cref);

  if (getModel().validState(oms_modelState_virgin|oms_modelState_instantiated))
  {
    // update start values in top level Modeldescription.xml to be exported in ssv templates
    values.updateModelDescriptionIntegerStartValue(cref, value);
    // check for local resources available
    if (values.hasResources())
    {
      return values.setIntegerResources(cref, value, getFullCref(), false, oms_modelState_virgin);
    }
    // check for resources in root
    else if (getParentSystem() && getParentSystem()->getValues().hasResources())
    {
      return getParentSystem()->getValues().setIntegerResources(getCref()+cref, value, getParentSystem()->getFullCref(), false, oms_modelState_virgin);
    }
    // check for resources in top level root
    else if (getParentSystem()->getParentSystem() && getParentSystem()->getParentSystem()->getValues().hasResources())
    {
      return getParentSystem()->getParentSystem()->getValues().setIntegerResources(getCref()+cref, value, getParentSystem()->getParentSystem()->getFullCref(), false, oms_modelState_virgin);
    }
    else
    {
      //inline parameter settings
      values.setInteger(cref, value);
    }
  }
  else
  {
    if (continuousTimeMode && allVariables[j].isInput() && allVariables[j].isDiscrete())
      return deferInput(cref, allVariables[j].getType(), value);

    fmi3ValueReference vr = allVariables[j].getValueReferenceFMI3();
    switch (allVariables[j].getNumericType())
    {
      case oms_signal_numeric_type_INT64:
      {
        int64_t v = static_cast<int64_t>(value);
        if (fmi3OK != fmi3_setInt64(instance, &vr, 1, &v, 1))
          return oms_status_error;
        break;
      }
      case oms_signal_numeric_type_INT32:
      {
        int32_t v = static_cast<int32_t>(value);
        if (fmi3OK != fmi3_setInt32(instance, &vr, 1, &v, 1))
          return oms_status_error;
        break;
      }
      case oms_signal_numeric_type_INT16:
      {
        int16_t v = static_cast<int16_t>(value);
        if (fmi3OK != fmi3_setInt16(instance, &vr, 1, &v, 1))
          return oms_status_error;
        break;
      }
      case oms_signal_numeric_type_INT8:
      {
        int8_t v = static_cast<int8_t>(value);
        if (fmi3OK != fmi3_setInt8(instance, &vr, 1, &v, 1))
          return oms_status_error;
        break;
      }
      case oms_signal_numeric_type_UINT64:
      {
        uint64_t v = static_cast<uint64_t>(value);
        if (fmi3OK != fmi3_setUInt64(instance, &vr, 1, &v, 1))
          return oms_status_error;
        break;
      }
      case oms_signal_numeric_type_UINT32:
      {
        uint32_t v = static_cast<uint32_t>(value);
        if (fmi3OK != fmi3_setUInt32(instance, &vr, 1, &v, 1))
          return oms_status_error;
        break;
      }
      case oms_signal_numeric_type_UINT16:
      {
        uint16_t v = static_cast<uint16_t>(value);
        if (fmi3OK != fmi3_setUInt16(instance, &vr, 1, &v, 1))
          return oms_status_error;
        break;
      }
      case oms_signal_numeric_type_UINT8:
      {
        uint8_t v = static_cast<uint8_t>(value);
        if (fmi3OK != fmi3_setUInt8(instance, &vr, 1, &v, 1))
          return oms_status_error;
        break;
      }
      default:
        return logError("Unsupported Numeric Type for var: \"" + std::string(cref.c_str()) + "\"");
    }
  }

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::deleteStartValue(const ComRef& cref)
{
  // check for local resources
  if (values.hasResources())
  {
    return values.deleteStartValueInResources(cref);
  }
  // check for resources in root
  else if (getParentSystem() && getParentSystem()->getValues().hasResources())
  {
    return getParentSystem()->getValues().deleteStartValueInResources(getCref()+cref);
  }
  // check for resources in top level root
  else if (getParentSystem()->getParentSystem() && getParentSystem()->getParentSystem()->getValues().hasResources())
  {
    return getParentSystem()->getParentSystem()->getValues().deleteStartValueInResources(getCref()+cref);
  }
  else
  {
    return values.deleteStartValue(cref);
  }

  return oms_status_error;
}

oms_status_enu_t oms::ComponentFMU3ME::setValuesResources(Values& values)
{
  // set all ssv and ssm resources from the old component to replacing component
  this->values.parameterResources = values.parameterResources;
  // set all user define values from the old component to replacing component as user defined values have higher priority
  // over modeldescription.xml
  this->values.realStartValues = values.realStartValues;
  this->values.integerStartValues = values.integerValues;
  this->values.booleanStartValues = values.booleanStartValues;

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::updateOrDeleteStartValueInReplacedComponent(std::vector<std::string>& warningList)
{
  // check for local resources available
  if (values.hasResources())
  {
    return values.updateOrDeleteStartValueInReplacedComponent(values, this->getCref(), warningList);
  }
  // check for resources in root
  else if (getParentSystem() && getParentSystem()->getValues().hasResources())
  {
    return getParentSystem()->getValues().updateOrDeleteStartValueInReplacedComponent(values, this->getCref(), warningList);
  }
  // check for resources in top level root
  else if (getParentSystem()->getParentSystem() && getParentSystem()->getParentSystem()->getValues().hasResources())
  {
    return getParentSystem()->getParentSystem()->getValues().updateOrDeleteStartValueInReplacedComponent(values, this->getCref(), warningList);
  }
  else
  {
    // inline parameter settings, no need to update the values
    return oms_status_ok;
  }

  return oms_status_error;
}

oms_status_enu_t oms::ComponentFMU3ME::setReal(const ComRef& cref, double value)
{
  CallClock callClock(clock);
  int j=-1;
  for (size_t i = 0; i < allVariables.size(); i++)
  {
    if (allVariables[i].getCref() == cref && allVariables[i].isTypeReal())
    {
      j = i;
      break;
    }
  }

  if (!fmu || j < 0)
    return logError_UnknownSignal(getFullCref() + cref);

  if (getModel().validState(oms_modelState_virgin|oms_modelState_enterInstantiation|oms_modelState_instantiated))
    if (allVariables[j].isCalculated() || allVariables[j].isIndependent())
      return logWarning("It is not allowed to provide a start value if initial=\"calculated\" or causality=\"independent\".");

  if (getModel().validState(oms_modelState_virgin|oms_modelState_instantiated))
  {
    // update start values in top level Modeldescription.xml to be exported in ssv templates
    values.updateModelDescriptionRealStartValue(cref, value);
    // check for local resources available
    if (values.hasResources())
    {
      values.copyModelDescriptionUnitToResources(values);
      return values.setRealResources(cref, value, getFullCref(), false, oms_modelState_virgin);
    }
    // check for resources in root
    else if (getParentSystem() && getParentSystem()->getValues().hasResources())
    {
      getParentSystem()->getValues().copyModelDescriptionUnitToResources(values);
      return getParentSystem()->getValues().setRealResources(getCref()+cref, value, getParentSystem()->getFullCref(), false, oms_modelState_virgin);
    }
    // check for resources in top level root
    else if (getParentSystem()->getParentSystem() && getParentSystem()->getParentSystem()->getValues().hasResources())
    {
      getParentSystem()->getParentSystem()->getValues().copyModelDescriptionUnitToResources(values);
      return getParentSystem()->getParentSystem()->getValues().setRealResources(getCref()+cref, value, getParentSystem()->getParentSystem()->getFullCref(), false, oms_modelState_virgin);
    }
    else
    {
      //inline parameter settings
      values.setReal(cref, value);
    }
  }
  else
  {
    if (continuousTimeMode && allVariables[j].isInput() && allVariables[j].isDiscrete())
      return deferInput(cref, allVariables[j].getType(), value);

    fmi3ValueReference vr = allVariables[j].getValueReferenceFMI3();
    switch (allVariables[j].getNumericType())
    {
      case oms_signal_numeric_type_FLOAT64:
      {
        if (fmi3OK != fmi3_setFloat64(instance, &vr, 1, &value, 1))
          return oms_status_error;
        break;
      }
      case oms_signal_numeric_type_FLOAT32:
      {
        float value_= static_cast<float>(value);
        if (fmi3OK != fmi3_setFloat32(instance, &vr, 1, &value_, 1))
          return oms_status_error;
        break;
      }
      default:
        return logError("Unsupported Numeric Type for var: \"" + std::string(cref.c_str()) + "\"");
    }
  }

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::setString(const ComRef& cref, const std::string& value)
{
  CallClock callClock(clock);
  int j=-1;
  for (size_t i = 0; i < allVariables.size(); i++)
  {
    if (allVariables[i].getCref() == cref && allVariables[i].isTypeString())
    {
      j = i;
      break;
    }
  }

  if (!fmu || j < 0)
    return logError_UnknownSignal(getFullCref() + cref);

  if (getModel().validState(oms_modelState_virgin|oms_modelState_enterInstantiation|oms_modelState_instantiated))
    if (allVariables[j].isCalculated() || allVariables[j].isIndependent())
      return logWarning("It is not allowed to provide a start value if initial=\"calculated\" or causality=\"independent\".");

  if (getModel().validState(oms_modelState_virgin|oms_modelState_instantiated))
  {
    // update start values in top level Modeldescription.xml to be exported in ssv templates
    values.updateModelDescriptionStringStartValue(cref, value);
    // check for local resources available
    if (values.hasResources())
    {
      return values.setStringResources(cref, value, getFullCref(), false, oms_modelState_virgin);
    }
    // check for resources in root
    else if (getParentSystem() && getParentSystem()->getValues().hasResources())
    {
      return getParentSystem()->getValues().setStringResources(getCref()+cref, value, getParentSystem()->getFullCref(), false, oms_modelState_virgin);
    }
    // check for resources in top level root
    else if (getParentSystem()->getParentSystem() && getParentSystem()->getParentSystem()->getValues().hasResources())
    {
      return getParentSystem()->getParentSystem()->getValues().setStringResources(getCref()+cref, value, getParentSystem()->getParentSystem()->getFullCref(), false, oms_modelState_virgin);
    }
    else
    {
      //inline parameter settings
      values.setString(cref, value);
    }
  }
  else
  {
    fmi3ValueReference vr = allVariables[j].getValueReferenceFMI3();
    fmi3String value_ = value.c_str();
    if (fmi3OK != fmi3_setString(instance, &vr, 1, &value_, 1))
      return oms_status_error;
  }

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::setUnit(const ComRef &cref, const std::string &value)
{
  // set units to connectors
  for (auto &connector : connectors)
  {
    if (connector)
    {
      if (connector->getName() == cref)
      {
        connector->connectorUnits.clear();
        connector->connectorUnits[value] = {};
      }
    }
  }

  // set unit in top level modeldescription.xml
  values.updateModelDescriptionVariableUnit(cref, value);

  // check for local resources available
  if (values.hasResources())
  {
    return values.setUnitResources(cref, value, getFullCref());
  }
  // check for resources in root
  else if (getParentSystem() && getParentSystem()->getValues().hasResources())
  {
    return getParentSystem()->getValues().setUnitResources(getCref() + cref, value, getParentSystem()->getFullCref());
  }
  // check for resources in top level root
  else if (getParentSystem()->getParentSystem() && getParentSystem()->getParentSystem()->getValues().hasResources())
  {
    return getParentSystem()->getParentSystem()->getValues().setUnitResources(getCref() + cref, value, getParentSystem()->getParentSystem()->getFullCref());
  }
  else
  {
    // inline unit settings
    values.setUnit(cref, value);
  }
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::registerSignalsForResultFile(ResultWriter& resultFile)
{
  resultFileMapping.clear();

  if (Flags::WallTime())
    clock_id = resultFile.addSignal(std::string(getFullCref() + ComRef("$wallTime")), "wall-clock time [s]", SignalType_REAL);
  else
    clock_id = 0;

  for (unsigned int i=0; i<allVariables.size(); ++i)
  {
    if (!exportVariables[i])
      continue;

    auto const &var = allVariables[i];
    std::string name;
    bool exportNameUsed = !exportName.empty();
    // check for exportName, to be used in result file to map the variable to the correct signal in ssp
    if (!exportName.empty())
      name = std::string(ComRef(exportName) + var.getCref());
    else
      name = std::string(getFullCref() + var.getCref());

    const std::string& description = var.getDescription();
    if (var.isParameter())
    {
      SignalValue_t value;
      if (var.isTypeReal())
      {
        getReal(var.getCref(), value.realValue);
        resultFile.addParameter(name, description, SignalType_REAL, value, exportNameUsed);
      }
      else if (var.isTypeInteger())
      {
        getInteger(var.getCref(), value.intValue);
        resultFile.addParameter(name, description, SignalType_INT, value, exportNameUsed);
      }
      else if (var.isTypeBoolean())
      {
        getBoolean(var.getCref(), value.boolValue);
        resultFile.addParameter(name, description, SignalType_BOOL, value, exportNameUsed);
      }
      else
        logInfo("Parameter " + name + " will not be stored in the result file, because the signal type is not supported");
    }
    else
    {
      if (var.isTypeReal())
      {
        unsigned int ID = resultFile.addSignal(name, description, SignalType_REAL, exportNameUsed);
        if (ID)
          resultFileMapping[ID] = i;
      }
      else if (var.isTypeInteger())
      {
        unsigned int ID = resultFile.addSignal(name, description, SignalType_INT, exportNameUsed);
        if (ID)
          resultFileMapping[ID] = i;
      }
      else if (var.isTypeBoolean())
      {
        unsigned int ID = resultFile.addSignal(name, description, SignalType_BOOL, exportNameUsed);
        if (ID)
          resultFileMapping[ID] = i;
      }
      else
        logInfo("Variable " + name + " will not be stored in the result file, because the signal type is not supported");
    }
  }

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::updateSignals(ResultWriter& resultWriter)
{
  CallClock callClock(clock);

  if (clock_id)
  {
    SignalValue_t wallTime;
    wallTime.realValue = clock.getElapsedWallTime();
    resultWriter.updateSignal(clock_id, wallTime);
  }

  for (auto const &it : resultFileMapping)
  {
    unsigned int ID = it.first;
    Variable& var = allVariables[it.second];
    fmi3ValueReference vr = var.getValueReferenceFMI3();
    SignalValue_t value;
    if (var.isTypeReal())
    {
      if (oms_status_ok != getReal(vr, value.realValue, var.getNumericType()))
        return logError("failed to fetch variable " + std::string(var.getCref()));
      resultWriter.updateSignal(ID, value);
    }
    else if (var.isTypeInteger())
    {
      if (oms_status_ok != getInteger(vr, value.intValue, var.getNumericType()))
        return logError("failed to fetch variable " + std::string(var.getCref()));
      resultWriter.updateSignal(ID, value);
    }
    else if (var.isTypeBoolean())
    {
      if (oms_status_ok != getBoolean(vr, value.boolValue))
        return logError("failed to fetch variable " + std::string(var.getCref()));
      resultWriter.updateSignal(ID, value);
    }
  }

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::getContinuousStates(double* states)
{
  CallClock callClock(clock);
  fmi3Status fmistatus = fmi3_getContinuousStates(instance, states, getNumberOfContinuousStates());
  if (fmi3OK != fmistatus)
    return logError_FMUCall("fmi3_getContinuousStates", this);
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::setContinuousStates(double* states)
{
  CallClock callClock(clock);
  fmi3Status fmistatus = fmi3_setContinuousStates(instance, states, getNumberOfContinuousStates());
  if (fmi3OK != fmistatus)
    return logError_FMUCall("fmi3_setContinuousStates", this);
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::getDerivatives(double* derivatives)
{
  CallClock callClock(clock);
  fmi3Status fmistatus = fmi3_getContinuousStateDerivatives(instance, derivatives, getNumberOfContinuousStates());
  if (fmi3OK != fmistatus)
    return logError_FMUCall("fmi3_getContinuousStateDerivatives", this);
  return oms_status_ok;
}

/**
 * \brief fmi-ls-dae: switch the FMU into DAE mode.
 *
 * The switch is a structural parameter, so Configuration Mode is where it is
 * set — before initialization, and only once. After this the FMU no longer owes
 * the derivatives and the algebraic variables: the master sets them and reads
 * the residuals of F(t, x, x', z) = 0 back.
 */
oms_status_enu_t oms::ComponentFMU3ME::enableDaeMode()
{
  CallClock callClock(clock);

  if (!lsDae.isValid())
    return logError("FMU \"" + std::string(getFullCref()) + "\" carries no fmi-ls-dae manifest, so it has no DAE mode");

  if (daeMode)
    return oms_status_ok;

  if (!lsDae.isFullyImplicit())
    return logError("fmi-ls-dae: FMU \"" + std::string(getFullCref()) +
                    "\" states a semi-explicit DAE, which is not supported yet");

  // The number of continuous states is only known once the FMU has left
  // Initialization Mode, which is long after Configuration Mode; the checks that
  // need it are in validateDaeMode(), called from initialize().

  if (fmi3OK != fmi3_enterConfigurationMode(instance))
    return logError_FMUCall("fmi3_enterConfigurationMode", this);

  const fmi3ValueReference vr = lsDae.getEnableValueReference();
  const fmi3Boolean on = fmi3True;
  if (fmi3OK != fmi3_setBoolean(instance, &vr, 1, &on, 1))
  {
    fmi3_exitConfigurationMode(instance);
    return logError_FMUCall("fmi3_setBoolean (the fmi-ls-dae DAE-mode parameter)", this);
  }

  if (fmi3OK != fmi3_exitConfigurationMode(instance))
    return logError_FMUCall("fmi3_exitConfigurationMode", this);

  daeMode = true;
  return oms_status_ok;
}

/**
 * \brief The fmi-ls-dae checks that need the state count, which the FMU only
 *        reports once it has left Initialization Mode.
 */
oms_status_enu_t oms::ComponentFMU3ME::validateDaeMode()
{
  if (!daeMode)
    return oms_status_ok;

  // The state each derivative belongs to: a residual's dependency on a state and
  // on its derivative are the same column of the Jacobian, because one
  // difference quotient carries dF/dx + cj*dF/dder(x) together.
  // The `derivative` attribute is a value reference in FMI 3.0, where FMI 2.0 had
  // an index — the same change as the ModelStructure dependencies. fmi4c hands
  // the raw attribute through under its FMI 2.0 name, so what Variable calls the
  // state index is the state's value reference here.
  stateVrs.clear();
  for (const fmi3ValueReference vr : derivativeVrs)
  {
    const Variable* der = variableByFMI3ValueReference(vr);
    const Variable* state = der ? variableByFMI3ValueReference(der->getStateIndex()) : nullptr;
    if (!state)
    {
      logWarning("fmi-ls-dae: FMU \"" + std::string(getFullCref()) + "\" does not say which state the derivative at value reference " +
                 std::to_string(vr) + " belongs to; the DAE Jacobian will be treated as dense");
      stateVrs.clear();
      break;
    }
    stateVrs.push_back(state->getValueReferenceFMI3());
  }

  if (derivativeVrs.size() != getNumberOfContinuousStates())
    return logError("fmi-ls-dae: FMU \"" + std::string(getFullCref()) + "\" has " +
                    std::to_string(getNumberOfContinuousStates()) + " continuous states but its <ModelStructure> lists " +
                    std::to_string(derivativeVrs.size()) + " state derivatives");

  // The implicit form's residuals cover the state rows too, so a square system
  // wants one residual per state and per algebraic variable.
  const size_t wanted = getNumberOfContinuousStates() + lsDae.getAlgebraicVariables().size();
  if (lsDae.getResiduals().size() != wanted)
    return logError("fmi-ls-dae: FMU \"" + std::string(getFullCref()) + "\" states an implicit DAE with " +
                    std::to_string(getNumberOfContinuousStates()) + " states and " +
                    std::to_string(lsDae.getAlgebraicVariables().size()) + " algebraic variables, which wants " +
                    std::to_string(wanted) + " residuals, but lists " + std::to_string(lsDae.getResiduals().size()) +
                    "; only a square system can be integrated");

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::getDaeResiduals(double* residuals)
{
  CallClock callClock(clock);
  const std::vector<uint32_t>& vrs = lsDae.getResiduals();
  if (vrs.empty())
    return oms_status_ok;
  fmi3Status fmistatus = fmi3_getFloat64(instance, vrs.data(), vrs.size(), residuals, vrs.size());
  if (fmi3OK != fmistatus)
    return logError_FMUCall("fmi3_getFloat64 (fmi-ls-dae residuals)", this);
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::getFloat64(const std::vector<fmi3ValueReference>& vrs, double* values)
{
  CallClock callClock(clock);
  if (vrs.empty())
    return oms_status_ok;
  fmi3Status fmistatus = fmi3_getFloat64(instance, vrs.data(), vrs.size(), values, vrs.size());
  if (fmi3OK != fmistatus)
    return logError_FMUCall("fmi3_getFloat64", this);
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::getAlgebraicVariables(double* values)
{
  CallClock callClock(clock);
  const std::vector<uint32_t>& vrs = lsDae.getAlgebraicVariables();
  if (vrs.empty())
    return oms_status_ok;
  fmi3Status fmistatus = fmi3_getFloat64(instance, vrs.data(), vrs.size(), values, vrs.size());
  if (fmi3OK != fmistatus)
    return logError_FMUCall("fmi3_getFloat64 (fmi-ls-dae algebraic variables)", this);
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::setAlgebraicVariables(const double* values)
{
  CallClock callClock(clock);
  const std::vector<uint32_t>& vrs = lsDae.getAlgebraicVariables();
  if (vrs.empty())
    return oms_status_ok;
  fmi3Status fmistatus = fmi3_setFloat64(instance, vrs.data(), vrs.size(), values, vrs.size());
  if (fmi3OK != fmistatus)
    return logError_FMUCall("fmi3_setFloat64 (fmi-ls-dae algebraic variables)", this);
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::setDerivatives(const double* derivativeValues)
{
  CallClock callClock(clock);
  if (derivativeVrs.empty())
    return oms_status_ok;
  fmi3Status fmistatus = fmi3_setFloat64(instance, derivativeVrs.data(), derivativeVrs.size(),
                                         derivativeValues, derivativeVrs.size());
  if (fmi3OK != fmistatus)
    return logError_FMUCall("fmi3_setFloat64 (state derivatives)", this);
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::getNominalsOfContinuousStates(double* nominals)
{
  CallClock callClock(clock);
  fmi3Status fmistatus = fmi3_getNominalsOfContinuousStates(instance, nominals, getNumberOfContinuousStates());
  if (fmi3OK != fmistatus)
    return logError_FMUCall("fmi3_getNominalsOfContinuousStates", this);
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::getEventindicators(double* eventindicators)
{
  CallClock callClock(clock);
  fmi3Status fmistatus = fmi3_getEventIndicators(instance, eventindicators, nEventIndicators);
  if (fmi3OK != fmistatus)
    return logError_FMUCall("fmi3_getEventIndicators", this);
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::completedIntegratorStep(bool noSetFMUStatePriorToCurrentPoint, bool& enterEventMode, bool& terminateSimulation)
{
  CallClock callClock(clock);

  fmi3Boolean fmiEnterEventMode = fmi3False;
  fmi3Boolean fmiTerminateSimulation = fmi3False;

  fmi3Status status = fmi3_completedIntegratorStep(instance,
                                                   noSetFMUStatePriorToCurrentPoint ? fmi3True : fmi3False,
                                                   &fmiEnterEventMode,
                                                   &fmiTerminateSimulation);
  if (status != fmi3OK)
    return logError_FMUCall("fmi3_completedIntegratorStep", this);

  enterEventMode     = (fmiEnterEventMode == fmi3True);
  terminateSimulation = (fmiTerminateSimulation == fmi3True);

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::enterEventMode()
{
  CallClock callClock(clock);
  fmi3Status status = fmi3_enterEventMode(instance);
  if (status != fmi3OK)
    return logError_FMUCall("fmi3_enterEventMode", this);
  continuousTimeMode = false;
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::enterContinuousTimeMode()
{
  CallClock callClock(clock);
  fmi3Status status = fmi3_enterContinuousTimeMode(instance);
  if (status != fmi3OK)
    return logError_FMUCall("fmi3_enterContinuousTimeMode", this);
  continuousTimeMode = true;
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::getEventindicators(double* eventindicators, size_t size)
{
  CallClock callClock(clock);
  fmi3Status fmistatus = fmi3_getEventIndicators(instance, eventindicators, size);
  if (fmi3OK != fmistatus)
    return logError_FMUCall("fmi3_getEventIndicators", this);
  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::addSignalsToResults(const char* regex)
{
  std::regex exp(regex);
  for (unsigned int i=0; i<allVariables.size(); ++i)
  {
    if (exportVariables[i])
      continue;

    auto const &var = allVariables[i];

    // check for exportName, to be used in result file to map the variable to the correct signal in ssp
    std::string name;
    if (!exportName.empty())
      name = std::string(ComRef(exportName) + var.getCref());
    else
      name = std::string(getFullCref() + var.getCref());

    if(regex_match(name, exp))
    {
      //logInfo("added \"" + std::string(getFullCref() + var.getCref()) + "\" to results");
      exportVariables[i] = true;
    }
  }

  return oms_status_ok;
}

oms_status_enu_t oms::ComponentFMU3ME::removeSignalsFromResults(const char* regex)
{
  std::regex exp(regex);
  for (unsigned int i=0; i<allVariables.size(); ++i)
  {
    if (!exportVariables[i])
      continue;

    auto const &var = allVariables[i];

    // check for exportName, to be used in result file to map the variable to the correct signal in ssp
    std::string name;
    if (!exportName.empty())
      name = std::string(ComRef(exportName) + var.getCref());
    else
      name = std::string(getFullCref() + var.getCref());

    if(regex_match(name, exp))
    {
      //logInfo("removed \"" + std::string(getFullCref() + var.getCref()) + "\" from results");
      exportVariables[i] = false;
    }
  }

  return oms_status_ok;
}

void oms::ComponentFMU3ME::getFilteredSignals(std::vector<Connector>& filteredSignals) const
{
  for (unsigned int i = 0; i < allVariables.size(); ++i)
  {
    if (exportVariables[i])
      filteredSignals.push_back(allVariables[i].makeConnector(this->getFullCref()));
  }
}

oms_status_enu_t oms::ComponentFMU3ME::renameValues(const ComRef& oldCref, const ComRef& newCref)
{
  // check for local resources
  if (values.hasResources())
  {
    return values.renameInResources(oldCref, newCref);
  }
  // check for resources in root
  else if (getParentSystem() && getParentSystem()->getValues().hasResources())
  {
    return getParentSystem()->getValues().renameInResources(oldCref, newCref);
  }
  // check for resources in top level root
  else if (getParentSystem()->getParentSystem() && getParentSystem()->getParentSystem()->getValues().hasResources())
  {
    return getParentSystem()->getParentSystem()->getValues().renameInResources(oldCref, newCref);
  }
  else
  {
    return values.rename(oldCref, newCref);
  }

  return oms_status_error;
}
