# SITL-only UDP receiver. Never build on hardware targets.
if(NOT PX4_BOARD STREQUAL "px4_sitl")
  message(FATAL_ERROR "virtual_rc is restricted to px4_sitl")
endif()
px4_add_module(MODULE modules__simulation__virtual_rc MAIN virtual_rc
  SRCS VirtualRC.cpp DEPENDS rc)
