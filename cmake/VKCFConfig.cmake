# Relocatable Windows SDK for an existing build or the portable distribution.
if(TARGET VKCF::runtime)
  return()
endif()
get_filename_component(_vkcf_root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(_vkcf_bin "${_vkcf_root}/bin")
if(EXISTS "${_vkcf_root}/vkcf.dll")
  set(_vkcf_bin "${_vkcf_root}")
endif()
foreach(_file IN ITEMS "${_vkcf_bin}/vkcf.dll" "${_vkcf_bin}/vkcf.lib" "${_vkcf_root}/include/vkcf/vkcf.h")
  if(NOT EXISTS "${_file}")
    set(VKCF_FOUND FALSE)
    set(VKCF_NOT_FOUND_MESSAGE "Missing ${_file}. Build VKCF in Release x64 or point VKCF_DIR at the portable cmake directory.")
    return()
  endif()
endforeach()
add_library(VKCF::runtime SHARED IMPORTED)
set_target_properties(VKCF::runtime PROPERTIES
  IMPORTED_LOCATION "${_vkcf_bin}/vkcf.dll"
  IMPORTED_IMPLIB "${_vkcf_bin}/vkcf.lib"
  INTERFACE_INCLUDE_DIRECTORIES "${_vkcf_root}/include")
unset(_vkcf_bin)
unset(_vkcf_root)
