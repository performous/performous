include(GoogleTest)

set(SOURCE_FILES
	"analyzertest.cc"
	"analyzervoicetest.cc"
	"attachedpicturetest.cc"
	"bitmaptest.cc"
	"colortest.cc"
	"configitemtest.cc"
	"configurationtest.cc"
	"cycletest.cc"
	"danceenginetest.cc"
	"databasetest.cc"
	"fixednotegraphscalertest.cc"
	"fstest.cc"
	"gamerecordertest.cc"
	"gamereplay.cc"
	"gamereplaytest.cc"
	"guitarenginetest.cc"
	"hiscoretest.cc"
	"microphones_test.cc"
	"midifiletest.cc"
	"midiparsertest.cc"
	"notepowertest.cc"
	"notestarstest.cc"
	"notegraphscalerfactorytest.cc"
	"playerstest.cc"
	"playlisttest.cc"
	"previewbeatstest.cc"
	"singsessionsetuptest.cc"
	"songparserfactorytest.cc"
	"smsongparsertest.cc"
	"songcachetest.cc"
	"songitemstest.cc"
	"txtsongparsertest.cc"
	"relativedatetest.cc"
	"ringbuffertest.cc"
	"songfiltertest.cc"
	"songcollectionfiltertest.cc"
	"utiltest.cc"
	"vocalenginetest.cc"
	"xmlsongparsertest.cc"
	"imagetypetest.cc"
	"texturejobqueuetest.cc"

	"common.cc"
	"main.cc"
	"printer.cc"
	"stubs.cc"
)
set(GAME_SOURCES
	"../game/analyzer.cc"
	"../game/attachedpicture.cc"
	"../game/color.cc"
	"../game/configitem.cc"
	"../game/configuration.cc"
	"../game/danceengine.cc"
	"../game/database.cc"
	"../game/dynamicnotegraphscaler.cc"
	"../game/execname.cc"
	"../game/ffmpeg.cc"
	"../game/fixednotegraphscaler.cc"
	"../game/fs.cc"
	"../game/gamerecorder.cc"
	"../game/guitarengine.cc"
	"../game/hiscore.cc"
	"../game/image.cc"
	"../game/libxml++-impl.cc"
	"../game/log.cc"
	"../game/i18n.cc"
	"../game/json.cc"
	"../game/microphones.cc"
	"../game/midifile.cc"
	"../game/musicalscale.cc"
	"../game/notes.cc"
	"../game/notegraphscalerfactory.cc"
	"../game/platform.cc"
	"../game/players.cc"
	"../game/playlist.cc"
	"../game/previewbeats.cc"
	"../game/singsessionsetup.cc"
	"../game/relative_date.cc"
	"../game/song.cc"
	"../game/songcollectionfilter.cc"
	"../game/songfilter.cc"
	"../game/songparser-ini.cc"
	"../game/songparser-sm.cc"
	"../game/songparser-txt.cc"
	"../game/songparser-xml.cc"
	"../game/tone.cc"
	"../game/unicode.cc"
	"../game/util.cc"
	"../game/vocalengine.cc"

	"../game/i18n.cc"
	"../game/midifile.cc"
	"../game/midiparser.cc"
	"../game/json.cc"
	"../game/song.cc"
	"../game/songcache.cc"
	"../game/songitems.cc"
	"../game/songparser-ini.cc"
	"../game/songparser-sm.cc"
	"../game/songparser-txt.cc"
	"../game/songparser-xml.cc"
	"../game/songparserfactory.cc"
	"../game/songparserutil.cc"
	"../game/unicode.cc"
)

set(GTEST_REQUIRED "")

if(BUILD_TESTS STREQUAL "ON")
	set(GTEST_REQUIRED "REQUIRED")
endif()

find_package(GTest ${GTEST_REQUIRED})

if(GTest_FOUND)
	message(STATUS "Testing enabled: Building test host")


	set(CTEST_OUTPUT_ON_FAILURE TRUE)
	set(SOURCES ${SOURCE_FILES} ${HEADER_FILES} ${GAME_SOURCES})

	add_executable(performous_test ${SOURCES})
	target_compile_definitions(performous_test PRIVATE REPLAY_DIR="${CMAKE_CURRENT_SOURCE_DIR}/replays")

	find_package(Boost 1.70 CONFIG REQUIRED COMPONENTS program_options iostreams locale)
	target_link_libraries(performous_test PRIVATE Boost::boost Boost::iostreams Boost::program_options Boost::locale)

	find_package(fmt 8.1 REQUIRED CONFIG)
	target_link_libraries(performous_test PRIVATE fmt::fmt)

	# CppRESTSDK and their godforsaken U macro.
	if(fmt_VERSION VERSION_GREATER_EQUAL 9.0.0)
		target_compile_definitions(performous_test PRIVATE -D_TURN_OFF_PLATFORM_STRING)
	endif()

	find_package(ICU 65 REQUIRED uc data i18n io)
	target_link_libraries(performous_test PRIVATE ICU::uc ICU::data ICU::i18n ICU::io)

	# LibEpoxy < 1.2 crashes with binary drivers (nvidia & fglrx) when creating shaders
	# (see https://github.com/anholt/libepoxy/issues/23 for the exact problem)
	find_package(LibEpoxy 1.2 REQUIRED)
	target_include_directories(performous_test SYSTEM PRIVATE ${LibEpoxy_INCLUDE_DIRS})
	target_link_libraries(performous_test PRIVATE ${LibEpoxy_LIBRARIES})

	foreach(lib AVFormat SWResample SWScale AVCodec AVUtil)
		find_package(${lib} ${${lib}_REQUIRED_VERSION} REQUIRED)
		target_include_directories(performous_test SYSTEM PRIVATE ${${lib}_INCLUDE_DIRS})
		target_link_libraries(performous_test PRIVATE ${${lib}_LIBRARIES})
	endforeach(lib)

	find_package(LibXML++ REQUIRED)
	target_include_directories(performous_test SYSTEM PRIVATE ${LibXML++_INCLUDE_DIRS})
	target_link_libraries(performous_test PRIVATE ${LibXML++_LIBRARIES})

	target_link_libraries(performous_test PRIVATE ced) # Found or built by game/CMakeLists.txt

	find_package(Spdlog REQUIRED MODULE)

	target_link_libraries(performous_test PRIVATE GTest::gtest GTest::gmock)

	target_compile_definitions(performous_test PRIVATE $<IF:$<NOT:$<BOOL:${SPDLOG_FMT_EXTERNAL_HO}>>,SPDLOG_FMT_EXTERNAL,SPDLOG_FMT_EXTERNAL_HO> FMT_USE_CONSTEXPR)
	target_link_libraries(performous_test PRIVATE $<IF:$<NOT:$<BOOL:${SPDLOG_FMT_EXTERNAL_HO}>>,fmt::fmt,fmt::fmt-header-only> spdlog::spdlog_header_only)

	find_package(Threads)
	target_link_libraries(performous_test PRIVATE ced aubio ${LIBS} Threads::Threads)

	target_include_directories(performous_test PRIVATE ".." "../game" "${Performous_BINARY_DIR}/game")

	if(PERFORMOUS_WERROR)
		target_compile_options(performous_test PUBLIC ${PERFORMOUS_WERROR_FLAG})
		if(fmt_VERSION VERSION_LESS 10)
			target_compile_options(performous_test PUBLIC ${PERFORMOUS_FMT_FALSE_WARNINGS})
		endif()
	endif()

	find_package(SDL2 REQUIRED)
	if (TARGET SDL2::SDL2)
		target_link_libraries(performous_test PRIVATE SDL2::SDL2)
	else()
		list(REMOVE_ITEM SDL2_LIBRARIES SDL2::SDL2main)
		target_link_libraries(performous_test PRIVATE ${SDL2_LIBRARIES})
	endif()
	target_include_directories(performous_test PRIVATE ${SDL2_INCLUDE_DIRS}) # Newer SDL versions have proper CMake targets making this unnecessary, but we can't take it for granted.

	if(APPLE)
	target_link_libraries(performous_test PRIVATE "-framework CoreFoundation")
	endif()

	gtest_discover_tests(performous_test PROPERTIES TEST_DISCOVERY_TIMEOUT 30)

	# Image formats, and the libraries whose headers configuration.cc includes through audio.hh and game.hh
	foreach(lib PangoCairo LibRSVG ZLIB JPEG PNG WebP AVFormat LibEpoxy PortAudio GLM)
		find_package(${lib} ${${lib}_REQUIRED_VERSION} REQUIRED)
		message(STATUS "${lib} includes: ${${lib}_INCLUDE_DIRS}")
		target_include_directories(performous_test SYSTEM PRIVATE ${${lib}_INCLUDE_DIRS})
		target_link_libraries(performous_test PRIVATE ${${lib}_LIBRARIES})
	endforeach(lib)
	target_link_libraries(performous_test PRIVATE aubio) # Found or built by game/CMakeLists.txt
	if(WIN32)
		target_compile_definitions(performous_test PRIVATE EPOXY_SHARED)
	endif()


else()
	message(STATUS "Testing disabled: Package gtest missing")
endif()
