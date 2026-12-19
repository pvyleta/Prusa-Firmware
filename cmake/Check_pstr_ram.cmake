# Fails the build when a PSTR() string ended up in RAM (.data) instead of flash.
# See Firmware/pstr_merge.h: a PSTR() in a function with vague linkage (non-static inline,
# template) loses its section under LTO. Usage: cmake -DOBJDUMP=... -DELF=... -P this file.
cmake_minimum_required(VERSION 3.18)
execute_process(
  COMMAND ${OBJDUMP} -t ${ELF}
  OUTPUT_VARIABLE SYMBOLS
  RESULT_VARIABLE RESULT
  )
if(NOT RESULT EQUAL 0)
  message(FATAL_ERROR "${OBJDUMP} -t ${ELF} failed")
endif()
# PSTR() statics are named __c (C++: _ZZ<function>E3__c[_N], C: __c.N)
string(REGEX MATCHALL "[^\n]*[ \t]\\.data[ \t][^\n]*(E3__c(_[0-9]+)?|[ \t]__c\\.[0-9]+)\n" HITS "${SYMBOLS}")
if(HITS)
  message(FATAL_ERROR "PSTR() strings in RAM (make the function around them static):\n${HITS}")
endif()
