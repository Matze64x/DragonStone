add_library(game STATIC
	dialog_player.cpp
	dialog_player.hpp
	fights.cpp
	game.cpp
	game.hpp
	items.cpp
	save_version.hpp
	story_calls.cpp
)
target_include_directories(game PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(game PUBLIC formats model rpg world sim story PRIVATE engine_options)
