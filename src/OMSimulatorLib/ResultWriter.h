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

#ifndef _OMS_RESULTWRITER_H_
#define _OMS_RESULTWRITER_H_

#include "ComRef.h"
#include <functional>
#include <string>
#include <vector>

namespace oms
{
  enum SignalType_t
  {
    SignalType_REAL,
    SignalType_INT,
    SignalType_BOOL
  };

  union SignalValue_t
  {
    double realValue;
    int intValue;
    bool boolValue;
  };

  struct Signal
  {
    ComRef name;
    std::string description;
    SignalType_t type;
  };

  struct Parameter
  {
    Signal signal;
    SignalValue_t value;
  };

  /// Decides by the name in the result file whether a signal is selected.
  typedef std::function<bool(const std::string& name)> SignalMatcher;

  class ResultWriter
  {
  public:
    ResultWriter(unsigned int bufferSize);
    virtual ~ResultWriter();

    unsigned int addSignal(const ComRef& name, const std::string& description, SignalType_t type, bool exportNameUsed = false);
    void addParameter(const ComRef& name, const std::string& description, SignalType_t type, SignalValue_t value, bool exportNameUsed = false);

    bool create(const std::string& filename, double startTime, double stopTime);
    void close();
    void flush();

    void updateSignal(unsigned int id, SignalValue_t value);
    void emit(double time);

  private:
    // Stop the compiler generating methods for copying the object
    ResultWriter(ResultWriter const& copy);            // Not Implemented
    ResultWriter& operator=(ResultWriter const& copy); // Not Implemented

  protected:
    virtual bool createFile(const std::string& filename, double startTime, double stopTime) = 0;
    virtual void closeFile() = 0;
    virtual void writeFile() = 0;

    std::vector<Signal> signals;
    std::vector<Parameter> parameters;

    double* data_2;
    unsigned int bufferSize;
    unsigned int nEmits;
  };

  class VoidWriter :
    public ResultWriter
  {
  public:
    VoidWriter(unsigned int bufferSize) :ResultWriter(bufferSize) {}
    ~VoidWriter() {}

  protected:
    bool createFile(const std::string& filename, double startTime, double stopTime) {return true;}
    void closeFile() {}
    void writeFile() {}
  };
}

#endif
