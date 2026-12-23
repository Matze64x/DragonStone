add_library(game STATIC
	dialog_player.cpp
	dialog_player.hpp
	game.cpp
	game.hpp
	story_calls.cpp
)
target_include_directories(game PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(game PUBLIC formats model world sim story PRIVATE engine_options)
