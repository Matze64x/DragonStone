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
