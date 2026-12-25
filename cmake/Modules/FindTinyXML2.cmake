# - Try to find TinyXML2
# Once done, this will define
#
#  TinyXML2_FOUND - system has TinyXML2
#  TinyXML2_INCLUDE_DIRS - the TinyXML2 include directories
#  TinyXML2_LIBRARIES - link these to use TinyXML2
#  TinyXML2_VERSION - version of TinyXML2 found

include(LibFindMacros)

if(TARGET tinyxml2::tinyxml2)
	set(TinyXML2_LIBRARIES tinyxml2::tinyxml2)
	get_target_property(_tinyxml2_inc tinyxml2::tinyxml2 INTERFACE_INCLUDE_DIRECTORIES)
	if(_tinyxml2_inc)
		set(TinyXML2_INCLUDE_DIRS "${_tinyxml2_inc}")
	endif()
	set(TinyXML2_FOUND TRUE)
	return()
endif()

find_package(tinyxml2 CONFIG QUIET)
if(tinyxml2_FOUND AND TARGET tinyxml2::tinyxml2)
	get_target_property(_tinyxml2_imported tinyxml2::tinyxml2 IMPORTED)
	if(_tinyxml2_imported)
		set_target_properties(tinyxml2::tinyxml2 PROPERTIES IMPORTED_GLOBAL TRUE)
	endif()
	set(TinyXML2_LIBRARIES tinyxml2::tinyxml2)
	get_target_property(_tinyxml2_inc tinyxml2::tinyxml2 INTERFACE_INCLUDE_DIRECTORIES)
	if(_tinyxml2_inc)
		set(TinyXML2_INCLUDE_DIRS "${_tinyxml2_inc}")
	endif()
	set(TinyXML2_VERSION "${tinyxml2_VERSION}")
	set(TinyXML2_FOUND TRUE)
	if(NOT TinyXML2_FIND_QUIETLY)
		message(STATUS "Found TinyXML2 ${TinyXML2_VERSION} (config)")
	endif()
else()
	libfind_pkg_detect(TinyXML2 tinyxml2 FIND_PATH tinyxml2.h FIND_LIBRARY tinyxml2)
	libfind_process(TinyXML2)
	if(TinyXML2_FOUND AND TinyXML2_PKGCONF_VERSION)
		set(TinyXML2_VERSION ${TinyXML2_PKGCONF_VERSION})
	endif()
endif()
