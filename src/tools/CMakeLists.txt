add_executable(asset_tool
	asset_tool.cpp
	review.cpp
	review.hpp
	ways.cpp
	ways.hpp
	xml_names.cpp
	xml_names.hpp
)
target_link_libraries(asset_tool PRIVATE audio formats model world sim story game engine_options)
if (MSVC)
	target_sources(asset_tool PRIVATE "${PROJECT_SOURCE_DIR}/src/utf8.manifest")
endif()

if (MSVC)
	add_executable(crash_reader crash_reader.cpp)
	target_link_libraries(crash_reader PRIVATE dbghelp engine_options)
	target_sources(crash_reader PRIVATE "${PROJECT_SOURCE_DIR}/src/utf8.manifest")
else()
	# the presets build it everywhere, but there are only such reports on Windows
	add_custom_target(crash_reader)
endif()
