file(GLOB SOURCE_FILES
	"*.cc"
	"graphic/*.cc"
	"libda/*.cc"
	"songorder/*.cc"
	"utils/*.cc"
)
file(GLOB HEADER_FILES
	"*.hh"
	"graphic/*.hh"
	"songorder/*.hh"
	"utils/*.hh"
	"libda/*.hpp"
)
# Added further down only with QR code support (ENABLE_QRCODE)
list(REMOVE_ITEM SOURCE_FILES "${CMAKE_CURRENT_SOURCE_DIR}/qrcode.cc")
list(REMOVE_ITEM HEADER_FILES "${CMAKE_CURRENT_SOURCE_DIR}/qrcode.hh")
# Likewise, only with web microphones (ENABLE_WEBMIKE)
list(REMOVE_ITEM SOURCE_FILES "${CMAKE_CURRENT_SOURCE_DIR}/webmike.cc")
list(REMOVE_ITEM HEADER_FILES "${CMAKE_CURRENT_SOURCE_DIR}/webmike.hh")

if(WIN32)
	# We want to support all these version numbers:
	# 1.0 1.0.1 1.0+ 1.0.1+ 1.0-2-g123abcd 1.0.1-5-g123abcd
	# We use the 2-3 digits of the version as MAJOR.MINOR.PATCH
	# and the git patch number as TWEAK
	set(SUBSYSTEM_WIN32 WIN32)
	if(DEFINED ENV{ORIGINAL_TEMP})
		set (TMP_LOCATION $ENV{ORIGINAL_TEMP})
	elseif(DEFINED ENV{TEMP})
		set (TMP_LOCATION $ENV{TEMP})
	else()
		message(WARNING "Temp folder not found. CPack won't be able to create a proper installer.")
	endif()
	file(WRITE "${TMP_LOCATION}/source.txt" "${CMAKE_SOURCE_DIR}")
	file(WRITE "${TMP_LOCATION}/mingwroot.txt" "${CPACK_MINGW_SYSTEM_PREFIX}")
	string(REGEX REPLACE "\\." ";"  VERSIONING ${PROJECT_VERSION})
	list(GET VERSIONING -1 LAST_ENTRY)
	list(REMOVE_AT VERSIONING -1)
	string(REGEX REPLACE "^([0-9]+)(.*)$" "\\1;\\2"  LAST_ENTRIES ${LAST_ENTRY})
	list(GET LAST_ENTRIES 0 LAST_ENTRY_NUM)
	list(GET LAST_ENTRIES 1 LAST_ENTRY_ADD)
	list(APPEND VERSIONING ${LAST_ENTRY_NUM})

	list(GET VERSIONING 0 VERSION_MAJOR)
	list(LENGTH VERSIONING VERSION_LENGTH)
	if(VERSION_LENGTH GREATER 1)
		list(GET VERSIONING 1 VERSION_MINOR)
	endif()
	if(VERSION_LENGTH GREATER 2)
		list(GET VERSIONING 2 VERSION_PATCH)
	endif()

	string(REGEX REPLACE "^-([0-9]+)-.*$" "\\1" VERSION_TWEAK "${LAST_ENTRY_ADD}")

	set(VERSIONS "MAJOR" "MINOR" "PATCH" "TWEAK")
	foreach(v ${VERSIONS})
		if(NOT VERSION_${v} MATCHES "^[0-9]+$")
			set(VERSION_${v} "0")
		endif()
	endforeach()
	message(STATUS "Setting .exe version: ${VERSION_MAJOR}.${VERSION_MINOR}.${VERSION_PATCH}.${VERSION_TWEAK}")

	# Application manifest: sets the process code page to UTF-8 so narrow-string path conversions
	# can't fail on characters outside the legacy code page (issue #1093).
	set(PERFORMOUS_MANIFEST "${CMAKE_SOURCE_DIR}/win32/performous.manifest")
	if(MINGW)
		# MinGW has no manifest merging; embed it as the RT_MANIFEST (24) resource with ID 1.
		set(PERFORMOUS_RC_MANIFEST "1 24 \"${PERFORMOUS_MANIFEST}\"")
	else()
		set(PERFORMOUS_RC_MANIFEST "")
	endif()

	set(RESOURCE_FILES "${CMAKE_BINARY_DIR}/performous.rc")
	configure_file("../win32/performous.cmake.rc" "${RESOURCE_FILES}")
	if(MSVC)
		# MSVC merges .manifest sources into the linker-generated manifest.
		list(APPEND RESOURCE_FILES "${PERFORMOUS_MANIFEST}")
	endif()

	if(MINGW)
		# According to MinGW tools, we need to compile the rc file, and then link it into projects:
		# windres foo.rc foores.o
		# gcc -o foo.exe foo.o foores.o
		if(NOT CMAKE_RC_COMPILER)
			find_program(CMAKE_RC_COMPILER "${CPACK_MINGW_SYSTEM_PREFIX}/bin/windres")
		endif()
		if(NOT CMAKE_RC_COMPILER)
			message(STATUS "Cannot find windres. Will not create a versioned exe.")
			set(RESOURCE_FILES)
		else()
			set(CMAKE_RC_COMPILE_OBJECT "<CMAKE_RC_COMPILER> <FLAGS> -O coff <DEFINES> -i <SOURCE> -o <OBJECT>")
		endif()
	endif()
else()
	set(RESOURCE_FILES) #nothing
endif()

set(SOURCES ${SOURCE_FILES} ${HEADER_FILES} ${RESOURCE_FILES})

# Build main executable
add_executable(performous ${SUBSYSTEM_WIN32} ${SOURCES})
if(MSVC)
	# Our manifest already carries trustInfo; stop the linker adding a second copy.
	target_link_options(performous PRIVATE /MANIFESTUAC:NO)
endif()
# Libraries

find_package(Boost 1.70 CONFIG REQUIRED COMPONENTS program_options iostreams locale)
target_link_libraries(performous PRIVATE Boost::boost Boost::program_options Boost::iostreams Boost::locale)

find_package(ICU 65 REQUIRED uc data i18n io)
target_link_libraries(performous PRIVATE ICU::uc ICU::data ICU::i18n ICU::io)

# LibEpoxy < 1.2 crashes with binary drivers (nvidia & fglrx) when creating shaders
# (see https://github.com/anholt/libepoxy/issues/23 for the exact problem)
find_package(LibEpoxy 1.2 REQUIRED)
target_include_directories(performous SYSTEM PRIVATE ${LibEpoxy_INCLUDE_DIRS})
target_link_libraries(performous PRIVATE ${LibEpoxy_LIBRARIES})

find_package(PkgConfig REQUIRED)
pkg_check_modules(deps REQUIRED IMPORTED_TARGET glib-2.0 gio-2.0 gobject-2.0)

set(SELF_BUILT_GIT_BASE "https://github.com/performous" CACHE STRING "base path of the git trees used for self built dependencies")
set(SELF_BUILT_AUBIO "AUTO" CACHE STRING "rule to allow self build of Aubio dependency library [NEVER|AUTO*|ALWAYS]")
set(SELF_BUILT_JSON "AUTO" CACHE STRING "rule to allow self build of Json dependency library [NEVER|AUTO*|ALWAYS]")
# This is AUTO cause CED is not available on ubuntu
set(SELF_BUILT_CED "AUTO" CACHE STRING "rule to allow self build of Ced dependency library [NEVER|AUTO*|ALWAYS]")
set(SELF_BUILT_SPDLOG "AUTO" CACHE STRING "rule to allow self build of Spdlog dependency library [NEVER|AUTO*|ALWAYS]")

set(Aubio_REQUIRED_VERSION "0.4.9")

# Find all the libs that don't require extra parameters

if (MINGW)
	target_link_libraries(performous PRIVATE mingw32)
endif()
foreach(lib SDL2 PangoCairo LibRSVG LibXML++ AVFormat SWResample SWScale ZLIB JPEG PNG WebP PortAudio Fontconfig GLM Json Ced Aubio)
	find_package(${lib} ${${lib}_REQUIRED_VERSION} REQUIRED)
	message(STATUS "${lib} includes: ${${lib}_INCLUDE_DIRS}")
	target_include_directories(performous SYSTEM PRIVATE ${${lib}_INCLUDE_DIRS})
	target_link_libraries(performous PRIVATE ${${lib}_LIBRARIES})
	add_definitions(${${lib}_DEFINITIONS})
endforeach(lib)

find_package(fmt 8.1 REQUIRED CONFIG)
# CppRESTSDK and their godforsaken U macro.
if(fmt_VERSION VERSION_GREATER_EQUAL 9.0.0)
	target_compile_definitions(performous PRIVATE -D_TURN_OFF_PLATFORM_STRING)
endif()

find_package(Spdlog REQUIRED MODULE)

target_compile_definitions(performous PRIVATE $<IF:$<NOT:$<BOOL:${SPDLOG_FMT_EXTERNAL_HO}>>,SPDLOG_FMT_EXTERNAL,SPDLOG_FMT_EXTERNAL_HO> FMT_USE_CONSTEXPR)
target_link_libraries(performous PRIVATE $<IF:$<NOT:$<BOOL:${SPDLOG_FMT_EXTERNAL_HO}>>,fmt::fmt,fmt::fmt-header-only> spdlog::spdlog_header_only)

# Activating MIDI hardware (e-drums with USB/MIDI connection)
set(ENABLE_MIDI AUTO CACHE STRING "Use midi hardware (e-drums with USB/MIDI connection)")
set_property(CACHE ENABLE_MIDI PROPERTY STRINGS AUTO ON OFF)
if("AUTO" STREQUAL "${ENABLE_MIDI}")
	# Midi support not requested explicitly, best effort try to find it
	find_package(PortMidi QUIET)
	if(PortMidi_FOUND)
		message(STATUS "MIDI I/O support: Enabled (automatically found)")
	else()
		message(STATUS "MIDI I/O support: Disabled (libportmidi not found)")
	endif()
elseif(ENABLE_MIDI)
	# Midi support explicitly requested, make it mandatory
	find_package(PortMidi REQUIRED)
	message(STATUS "MIDI I/O support: Enabled (explicitly enabled)")
else()
	# Midi support explicitly disabled
	message(STATUS "MIDI I/O support: Disabled (explicitly disabled)")
endif()

if(PortMidi_FOUND)
	include_directories(${PortMidi_INCLUDE_DIRS})
	list(APPEND LIBS ${PortMidi_LIBRARIES})
	add_definitions("-DUSE_PORTMIDI")
endif()

# Activating webcam
set(ENABLE_WEBCAM AUTO CACHE STRING "Use webcam")
set_property(CACHE ENABLE_WEBCAM PROPERTY STRINGS AUTO ON OFF)
if("AUTO" STREQUAL "${ENABLE_WEBCAM}")
	# webcam support not requested explicitly, best effort try to find it
	find_package(OpenCV COMPONENTS core videoio)
	if(OPENCV_VIDEOIO_FOUND)
		message(STATUS "Webcam support: Enabled (automatically found)")
	else()
		message(STATUS "Webcam support: Disabled (OpenCV (libcv/libhighgui) not found)")
	endif()
elseif(ENABLE_WEBCAM)
	# webcam support explicitly requested, make it mandatory
	find_package(OpenCV REQUIRED core videoio)
	message(STATUS "Webcam support: Enabled (explicitly enabled)")
else()
	# webcam support explicitly disabled
	message(STATUS "Webcam support: Disabled (explicitly disabled)")
endif()

if(OPENCV_VIDEOIO_FOUND)
	target_include_directories(performous SYSTEM PRIVATE ${OpenCV_INCLUDE_DIRS})
	target_link_libraries(performous PRIVATE ${OpenCV_LIBS})
	add_definitions("-DUSE_OPENCV")
endif()

# Activating webserver
set(ENABLE_WEBSERVER AUTO CACHE STRING "Use webserver")
set_property(CACHE ENABLE_WEBSERVER PROPERTY STRINGS AUTO ON OFF)
set(SELF_BUILT_HTTPLIB "AUTO" CACHE STRING "rule to allow self build of HttpLib (cpp-httplib) dependency [NEVER|AUTO*|ALWAYS]")
if("AUTO" STREQUAL "${ENABLE_WEBSERVER}")
	# webserver not requested explicitly, best effort try to find it
	find_package(HttpLib QUIET)
	if(HttpLib_FOUND)
		message(STATUS "Webserver support: Enabled (automatically found)")
	else()
		message(STATUS "Webserver support: Disabled (cpp-httplib not found)")
	endif()
elseif(ENABLE_WEBSERVER)
	# webserver explicitly requested, make it mandatory. find_package(HttpLib
	# REQUIRED) configures with a fatal error when cpp-httplib is missing, so
	# reaching here without HttpLib_FOUND only happens on a stale cache.
	find_package(HttpLib REQUIRED)
	if(NOT HttpLib_FOUND)
		message(WARNING "Webserver support: cpp-httplib was requested but not found; "
			"clear the CMake cache or set SELF_BUILT_HTTPLIB=ALWAYS.")
	endif()
	message(STATUS "Webserver support: Enabled (explicitly enabled)")
else()
	# webserver explicitly disabled
	message(STATUS "Webserver support: Disabled (explicitly disabled)")
endif()

# if cpp-httplib is found, add it to the dependencies
if(HttpLib_FOUND)
	if(SELF_BUILT_HTTPLIB STREQUAL "ALWAYS")
		# First, as another dependency's include directory may hold an installed cpp-httplib (MacPorts)
		target_include_directories(performous SYSTEM BEFORE PRIVATE ${HttpLib_INCLUDE_DIRS})
	else()
		target_include_directories(performous SYSTEM PRIVATE ${HttpLib_INCLUDE_DIRS})
	endif()
	target_link_libraries(performous PRIVATE ${HttpLib_LIBRARIES})
	# Distros that ship cpp-httplib precompiled (Debian/Ubuntu) bake
	# CPPHTTPLIB_* defines into the library; the header must be compiled
	# with the same defines or the ABI will not match.
	target_compile_definitions(performous PRIVATE ${HttpLib_DEFINITIONS})
	# The request handlers run on a single-threaded httplib::ThreadPool (see
	# requesthandler.cc). When cpp-httplib is compiled with OpenSSL support
	# (CPPHTTPLIB_OPENSSL_SUPPORT, as propagated above for distro prebuilt
	# libraries), that pool's worker calls OPENSSL_thread_stop(), so OpenSSL
	# must be linked. Only add it in that case; header-only builds without
	# OpenSSL support keep the dependency-free link. The define may arrive
	# from pkg-config with a leading "-D", so strip it before matching.
	set(_httplib_defs "${HttpLib_DEFINITIONS}")
	list(TRANSFORM _httplib_defs REPLACE "^-D" "")
	if("CPPHTTPLIB_OPENSSL_SUPPORT" IN_LIST _httplib_defs)
		find_package(OpenSSL REQUIRED)
		target_link_libraries(performous PRIVATE OpenSSL::SSL OpenSSL::Crypto)
	endif()
	add_definitions("-DUSE_WEBSERVER")
endif()

# Phones as microphones, in their web browsers (webmike.cc): a second server, on HTTPS, since browsers give the
# microphone only to secure pages. Needs the webserver's cpp-httplib, with OpenSSL 3 for its TLS, and recent enough for
# its WebSockets: 0.56.0 is the first in which they have set_read_timeout(). Many distributions have an older one.
set(WEBMIKE_HTTPLIB_VERSION 0.56.0)
set(ENABLE_WEBMIKE AUTO CACHE STRING "Phones as microphones, in their web browsers")
set_property(CACHE ENABLE_WEBMIKE PROPERTY STRINGS AUTO ON OFF)
if(HttpLib_FOUND AND ENABLE_WEBMIKE)
	find_package(OpenSSL 3)
	# The version is read from the header, as not every way of finding cpp-httplib tells it
	unset(WEBMIKE_HTTPLIB_HEADER CACHE)
	find_file(WEBMIKE_HTTPLIB_HEADER httplib.h PATHS ${HttpLib_INCLUDE_DIRS} NO_DEFAULT_PATH)
	find_file(WEBMIKE_HTTPLIB_HEADER httplib.h)
	mark_as_advanced(WEBMIKE_HTTPLIB_HEADER)
	set(_httplib_version 0)
	if(WEBMIKE_HTTPLIB_HEADER)
		file(STRINGS "${WEBMIKE_HTTPLIB_HEADER}" _httplib_version_line REGEX "^#define CPPHTTPLIB_VERSION \"")
		if(_httplib_version_line MATCHES "\"([0-9.]+)")
			set(_httplib_version "${CMAKE_MATCH_1}")
		endif()
	endif()
	if(_httplib_version VERSION_LESS WEBMIKE_HTTPLIB_VERSION)
		set(WEBMIKE_REASON "needs cpp-httplib ${WEBMIKE_HTTPLIB_VERSION} or later, and this one is ${_httplib_version}; -DSELF_BUILT_HTTPLIB=ALWAYS downloads a newer one")
	elseif(NOT OpenSSL_FOUND OR (HttpLib_LIBRARY AND NOT "CPPHTTPLIB_OPENSSL_SUPPORT" IN_LIST _httplib_defs))
		set(WEBMIKE_REASON "needs OpenSSL 3, and cpp-httplib with OpenSSL support")
	else()
		set(WEBMIKE_REASON "")
	endif()
	if(NOT WEBMIKE_REASON AND NOT HttpLib_LIBRARY)
		# A header-only cpp-httplib: its TLS is turned on here. A prebuilt one (HttpLib_LIBRARY) needs its own.
		target_compile_definitions(performous PRIVATE CPPHTTPLIB_OPENSSL_SUPPORT)
	endif()
	if(NOT WEBMIKE_REASON)
		target_sources(performous PRIVATE webmike.cc webmike.hh)
		target_link_libraries(performous PRIVATE OpenSSL::SSL OpenSSL::Crypto)
		target_compile_definitions(performous PRIVATE USE_WEBMIKE)
		message(STATUS "Web microphones: Enabled")
	elseif(ENABLE_WEBMIKE STREQUAL "AUTO")
		message(NOTICE "Web microphones: Disabled (${WEBMIKE_REASON})")
	else()
		message(FATAL_ERROR "Web microphones: ${WEBMIKE_REASON}")
	endif()
elseif(NOT ENABLE_WEBMIKE)
	message(STATUS "Web microphones: Disabled (explicitly disabled)")
else()
	message(STATUS "Web microphones: Disabled (needs the webserver)")
endif()

# QR codes on screen (the webserver's address), with Nayuki's qrcodegen:
#   AUTO: (default) only if qrcodegen is installed; nothing is downloaded.
#   ON:   required; if it is not installed, a pinned copy is downloaded and SHA-256 verified (FindQrCodeGen.cmake).
#   OFF:  not built.
set(ENABLE_QRCODE AUTO CACHE STRING "QR codes on screen")
set_property(CACHE ENABLE_QRCODE PROPERTY STRINGS AUTO ON OFF)
# Only the webserver uses QR codes, so they are left out without it, whatever ENABLE_QRCODE says.
# Anything else that comes to use them belongs in this condition.
if(HttpLib_FOUND)
	set(QRCODE_NEEDED TRUE)
else()
	set(QRCODE_NEEDED FALSE)
endif()
if(NOT QRCODE_NEEDED)
	set(QrCodeGen_FOUND FALSE)
elseif(ENABLE_QRCODE STREQUAL "AUTO")
	set(QRCODEGEN_ALLOW_DOWNLOAD OFF)
	find_package(QrCodeGen MODULE)
elseif(ENABLE_QRCODE)
	set(QRCODEGEN_ALLOW_DOWNLOAD ON)
	find_package(QrCodeGen REQUIRED MODULE)
else()
	set(QrCodeGen_FOUND FALSE)
endif()
if(QrCodeGen_FOUND)
	target_sources(performous PRIVATE qrcode.cc qrcode.hh)
	target_link_libraries(performous PRIVATE QrCodeGen::QrCodeGen)
	target_compile_definitions(performous PRIVATE USE_QRCODE)
	message(STATUS "QR code support: Enabled")
elseif(NOT QRCODE_NEEDED)
	message(STATUS "QR code support: Disabled (only the webserver uses it, and that is disabled)")
else()
	# NOTICE, not STATUS, so that leaving an optional feature out stands out from the rest of the output
	if(ENABLE_QRCODE STREQUAL "AUTO")
		set(QRCODE_REASON "qrcodegen was not found")
		set(QRCODE_HINT "To build it, install qrcodegen (libqrcodegencpp-dev on Debian and Ubuntu, libqrcodegencpp-devel on Fedora), or configure with -DENABLE_QRCODE=ON to download it.")
	else()
		set(QRCODE_REASON "ENABLE_QRCODE is OFF")
		set(QRCODE_HINT "To build it, configure with -DENABLE_QRCODE=AUTO or -DENABLE_QRCODE=ON.")
	endif()
	message(NOTICE
		"QR code support: Disabled: ${QRCODE_REASON}, so this optional feature is left out.\n"
		"   The main menu will show the webserver's address as text only, without a QR code to scan.\n"
		"   ${QRCODE_HINT}")
endif()

if(WIN32)
	add_definitions("-DEPOXY_SHARED")
	set(BIN_INSTALL .)  # Straight to Program Files/Performous with no bin subfolder.
	if(HttpLib_FOUND)
	  target_link_libraries(performous PRIVATE wsock32 ws2_32 iphlpapi)
	endif()
elseif(APPLE)
	set(BIN_INSTALL MacOS)
else()
	set(BIN_INSTALL bin)
endif()

if(APPLE)
	list(APPEND LIBS "-framework Accelerate -framework CoreFoundation")
endif()

find_package(Threads)
target_link_libraries(performous PRIVATE ced aubio ${LIBS} PkgConfig::deps Threads::Threads)

if (NOT APPLE)
	install(TARGETS performous DESTINATION ${BIN_INSTALL})
endif()

if (APPLE AND ${CMAKE_GENERATOR} STREQUAL "Xcode")
	set(PATH "$ENV{PATH}")
	EXECUTE_PROCESS(
		COMMAND /usr/bin/defaults read -g AppleLanguages
		OUTPUT_VARIABLE PERFORMOUS_LANG
		OUTPUT_STRIP_TRAILING_WHITESPACE
	)
	string(REGEX REPLACE
	"[ \"\(\)\t\r\n]"
	""
	PERFORMOUS_LANG
	${PERFORMOUS_LANG}
	)
	string(REGEX REPLACE
	"-([A-Z][A-Z]),"
	"_\\1; "
	PERFORMOUS_LANG
	${PERFORMOUS_LANG}
	)
	set(PERFORMOUS_LANG ${PERFORMOUS_LANG})
	list(GET PERFORMOUS_LANG 0 PERFORMOUS_LANG)
	set_target_properties(performous PROPERTIES
	XCODE_SCHEME_EXECUTABLE "${CMAKE_INSTALL_PREFIX}/${BIN_INSTALL}/performous"
	XCODE_SCHEME_ARGUMENTS "--log debug"
	XCODE_SCHEME_ENVIRONMENT "FONTCONFIG_PATH=\"${CMAKE_INSTALL_SYSCONFDIR}/fonts\";
	GDK_PIXBUF_MODULE_FILE=\"\";
	LANG=\"${PERFORMOUS_LANG}.UTF-8\""
	)
endif()

set_target_properties(performous PROPERTIES INSTALL_RPATH_USE_LINK_PATH TRUE)  # Store library paths in executable
set_target_properties(performous PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})  # Produce executable in build/, not build/game/

# Capitalized Performous.exe on Windows (this is considered more beautiful).
if(WIN32)
	set_target_properties(performous PROPERTIES OUTPUT_NAME "Performous")
endif()

if(PERFORMOUS_WERROR)
	target_compile_options(performous PUBLIC ${PERFORMOUS_WERROR_FLAG})
	if(fmt_VERSION VERSION_LESS 10)
		target_compile_options(performous PUBLIC ${PERFORMOUS_FMT_FALSE_WARNINGS})
	endif()
endif()

# Generate config.hh
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/config.cmake.hh" "${CMAKE_CURRENT_BINARY_DIR}/config.hh" @ONLY)
target_include_directories(performous PRIVATE "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")

if(WIN32 AND MSVC)
	install(CODE [[
		file(GET_RUNTIME_DEPENDENCIES
			RESOLVED_DEPENDENCIES_VAR deps_resolved
			UNRESOLVED_DEPENDENCIES_VAR deps_unresolved
			EXECUTABLES $<TARGET_FILE:performous>
			PRE_EXCLUDE_REGEXES "api-ms-*" "ext-ms-*"
			POST_EXCLUDE_REGEXES ".*system32/.*\\.dll"
			)
		message(STATUS "Resolving runtime dependencies for $<TARGET_FILE:performous>")
		foreach(dep ${deps_resolved})
			file(INSTALL ${dep} DESTINATION ${CMAKE_INSTALL_PREFIX})
		endforeach()
		foreach(dep ${deps_unresolved})
			message(WARNING "Runtime dependency ${dep} could not be resolved.")
		endforeach()
		]])
elseif(MINGW)
	install(
		CODE [[
		## Hack: CPack doesn't know about the original source folder.
		if(DEFINED ENV{ORIGINAL_TEMP})
			set (TMP_LOCATION $ENV{ORIGINAL_TEMP})
		elseif(DEFINED ENV{TEMP})
			set (TMP_LOCATION $ENV{TEMP})
		else()
			message(WARNING "Temp folder not found. CPack won't be able to create a proper installer.")
		endif()
		file (READ "${TMP_LOCATION}/source.txt" CPACK_TOP_SOURCE_DIR)
		file (READ "${TMP_LOCATION}/mingwroot.txt" CPACK_MINGW_SYSTEM_PREFIX)
		execute_process(
			COMMAND "${CPACK_MINGW_SYSTEM_PREFIX}/../usr/bin/bash.exe" -l -c
			'${CPACK_TOP_SOURCE_DIR}/win32/mingw64/copydlldeps.sh --indir ${CMAKE_INSTALL_PREFIX} --destdir ${CMAKE_INSTALL_PREFIX} --recursivesrcdir ${CPACK_MINGW_SYSTEM_PREFIX} --copy --objdump ${CPACK_MINGW_SYSTEM_PREFIX}/bin/objdump.exe'
			WORKING_DIRECTORY "${CPACK_MINGW_SYSTEM_PREFIX}"
			COMMAND_ECHO STDOUT
			OUTPUT_STRIP_TRAILING_WHITESPACE
			ECHO_OUTPUT_VARIABLE
			OUTPUT_VARIABLE COMMAND_OUTPUT
			ERROR_STRIP_TRAILING_WHITESPACE
			ECHO_ERROR_VARIABLE
			ERROR_VARIABLE COMMAND_OUTPUT
		)
	file(INSTALL
		"${CPACK_MINGW_SYSTEM_PREFIX}/etc/fonts/fonts.conf"
		"${CPACK_MINGW_SYSTEM_PREFIX}/etc/fonts/conf.d"
		DESTINATION "${CMAKE_INSTALL_PREFIX}"
		)
		## Hack: add performous' fonts dir to the config.
		file(READ "${CMAKE_INSTALL_PREFIX}/fonts.conf" FILE_CONTENTS)
		string(REPLACE "<dir>WINDOWSFONTDIR</dir>" "<dir prefix='relative'>./fonts</dir>\n\t<dir>WINDOWSFONTDIR</dir>" FILE_CONTENTS "${FILE_CONTENTS}")
		file(WRITE "${CMAKE_INSTALL_PREFIX}/fonts.conf" "${FILE_CONTENTS}")
		]]
	)
endif()
