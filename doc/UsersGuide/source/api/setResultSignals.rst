#CAPTION#
setResultSignals
----------------

Write only the signals with the given names to the result file.
#END#


#CAPI#
.. code-block:: c

  oms_status_enu_t oms_setResultSignals(const char* cref, const char* const* names, int nNames);

#END#

#DESCRIPTION#
The names are the full names of the signals in the result file, not regular
expressions. Names without a signal are ignored.
#END#
