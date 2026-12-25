add_library(profile STATIC
	profile.cpp
	profile.hpp
)
target_include_directories(profile PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(profile PRIVATE engine_options)
