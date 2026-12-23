add_library(world STATIC
	level.cpp
	level.hpp
)
target_include_directories(world PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(world PUBLIC formats model PRIVATE engine_options)
