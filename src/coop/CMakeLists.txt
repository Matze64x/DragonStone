add_library(coop STATIC
	shared_game.cpp
	shared_game.hpp
)
target_include_directories(coop PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(coop PUBLIC game net PRIVATE engine_options)
