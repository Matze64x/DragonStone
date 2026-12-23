add_library(story STATIC
	story_machine.cpp
	story_machine.hpp
)
target_include_directories(story PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(story PUBLIC formats PRIVATE engine_options)
