# Nayuki's QR Code generator, C++ version (MIT): https://www.nayuki.io/page/qr-code-generator-library
#
# An installed copy is preferred: pkg-config qrcodegencpp (Debian/Ubuntu libqrcodegencpp-dev, Fedora
# libqrcodegencpp-devel), or vcpkg's nayuki-qr-code-generator port (a CMake package). Otherwise the
# pinned release source is downloaded over HTTPS, its SHA-256 is checked before it is used, and the one source
# file is built here (the project has no CMake build of its own).
# Pinned: GitHub's archive of the v1.8.0 tag (the project publishes no C++ release asset). Its SHA-256 is the one
# Debian's signed qr-code-generator_1.8.0-1.2.dsc records for qr-code-generator_1.8.0.orig.tar.gz, and the two
# files are byte-identical.
# Offline or audited builds: -DFETCHCONTENT_SOURCE_DIR_QRCODEGEN=<dir> uses a copy you have vetted yourself.
# Set QRCODEGEN_ALLOW_DOWNLOAD to OFF to use only an installed copy (or that directory): QrCodeGen_FOUND is then
# false without one.
#
# Defines QrCodeGen_FOUND and the target QrCodeGen::QrCodeGen. Header: qrcodegen.hpp.

if(TARGET QrCodeGen::QrCodeGen)
	set(QrCodeGen_FOUND TRUE)
	return()
endif()

find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
	pkg_check_modules(QRCODEGENCPP QUIET IMPORTED_TARGET GLOBAL qrcodegencpp)
endif()
if(NOT QRCODEGENCPP_FOUND)
	find_package(unofficial-nayuki-qr-code-generator CONFIG QUIET)
endif()

if(QRCODEGENCPP_FOUND)
	add_library(QrCodeGen::QrCodeGen ALIAS PkgConfig::QRCODEGENCPP)
	set(QrCodeGen_VERSION "${QRCODEGENCPP_VERSION}")
	message(STATUS "QR code generator: using installed ${QRCODEGENCPP_VERSION}")
elseif(TARGET unofficial::nayuki-qr-code-generator::nayuki-qr-code-generator)
	set_target_properties(unofficial::nayuki-qr-code-generator::nayuki-qr-code-generator PROPERTIES IMPORTED_GLOBAL TRUE)
	add_library(QrCodeGen::QrCodeGen ALIAS unofficial::nayuki-qr-code-generator::nayuki-qr-code-generator)
	message(STATUS "QR code generator: using installed unofficial-nayuki-qr-code-generator (vcpkg)")
elseif(DEFINED QRCODEGEN_ALLOW_DOWNLOAD AND NOT QRCODEGEN_ALLOW_DOWNLOAD AND NOT FETCHCONTENT_SOURCE_DIR_QRCODEGEN)
	set(QrCodeGen_FOUND FALSE)
	if(QrCodeGen_FIND_REQUIRED)
		message(FATAL_ERROR "QR code generator: not installed (pkg-config qrcodegencpp), and downloading is off")
	endif()
	return()
else()
	include(FetchContent)
	set(_qrcodegen_url "https://github.com/nayuki/QR-Code-generator/archive/refs/tags/v1.8.0.tar.gz")
	set(_qrcodegen_sha256 "2ec0a4d33d6f521c942eeaf473d42d5fe139abcfa57d2beffe10c5cf7d34ae60")
	set(_qrcodegen_extra "")
	if(NOT CMAKE_VERSION VERSION_LESS 3.24)
		set(_qrcodegen_extra DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
	endif()
	set(_qrcodegen_tls_verify "${CMAKE_TLS_VERIFY}")
	set(CMAKE_TLS_VERIFY ON)  # Off by default before CMake 3.31
	FetchContent_Declare(qrcodegen
		URL "${_qrcodegen_url}"
		URL_HASH SHA256=${_qrcodegen_sha256}
		${_qrcodegen_extra}
	)
	if(NOT FETCHCONTENT_SOURCE_DIR_QRCODEGEN)
		message(STATUS "QR code generator: not installed; using ${_qrcodegen_url} (SHA-256 ${_qrcodegen_sha256})")
	endif()
	FetchContent_MakeAvailable(qrcodegen)  # It has no CMakeLists.txt, so this only downloads and unpacks it
	set(CMAKE_TLS_VERIFY "${_qrcodegen_tls_verify}")
	add_library(performous_qrcodegen STATIC "${qrcodegen_SOURCE_DIR}/cpp/qrcodegen.cpp")
	target_include_directories(performous_qrcodegen SYSTEM PUBLIC "${qrcodegen_SOURCE_DIR}/cpp")
	target_compile_features(performous_qrcodegen PUBLIC cxx_std_11)
	set_target_properties(performous_qrcodegen PROPERTIES POSITION_INDEPENDENT_CODE ON)
	add_library(QrCodeGen::QrCodeGen ALIAS performous_qrcodegen)
	set(QrCodeGen_VERSION 1.8.0)
	message(STATUS "QR code generator: using downloaded ${QrCodeGen_VERSION}")
endif()

set(QrCodeGen_FOUND TRUE)
