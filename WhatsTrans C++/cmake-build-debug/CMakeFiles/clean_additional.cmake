# Additional clean files
cmake_minimum_required(VERSION 3.16)

if("${CONFIG}" STREQUAL "" OR "${CONFIG}" STREQUAL "Debug")
  file(REMOVE_RECURSE
  "CMakeFiles\\WhatsTransPlus_autogen.dir\\AutogenUsed.txt"
  "CMakeFiles\\WhatsTransPlus_autogen.dir\\ParseCache.txt"
  "WhatsTransPlus_autogen"
  )
endif()
