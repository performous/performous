# - Try to find pugixml
# Once done, this will define
#
#  PugiXML_FOUND - system has pugixml
#  PugiXML_INCLUDE_DIRS - the pugixml include directories
#  PugiXML_LIBRARIES - link these to use pugixml

include(FindPackageHandleStandardArgs)

find_package(pugixml CONFIG QUIET)
if(pugixml_FOUND)
	set(_pugixml_target "")
	if(TARGET pugixml::pugixml)
		set(_pugixml_target pugixml::pugixml)
	elseif(TARGET pugixml)
		set(_pugixml_target pugixml)
	endif()
	if(_pugixml_target)
		get_target_property(PugiXML_INCLUDE_DIRS ${_pugixml_target} INTERFACE_INCLUDE_DIRECTORIES)
		if(NOT PugiXML_INCLUDE_DIRS)
			find_path(PugiXML_INCLUDE_DIR NAMES pugixml.hpp)
			if(PugiXML_INCLUDE_DIR)
				set(PugiXML_INCLUDE_DIRS ${PugiXML_INCLUDE_DIR})
			endif()
		endif()
		set(PugiXML_LIBRARIES ${_pugixml_target})
		set(PugiXML_VERSION ${pugixml_VERSION})
		find_package_handle_standard_args(PugiXML
			REQUIRED_VARS PugiXML_LIBRARIES PugiXML_INCLUDE_DIRS
			VERSION_VAR PugiXML_VERSION
		)
		return()
	endif()
endif()

include(LibFindMacros)

libfind_pkg_detect(PugiXML pugixml
	FIND_PATH pugixml.hpp
	FIND_LIBRARY pugixml
)

libfind_process(PugiXML)
