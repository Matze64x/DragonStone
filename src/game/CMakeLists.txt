add_library(game STATIC
	archive.hpp
	buildings.cpp
	cheats.cpp
	copies.cpp
	creature.cpp
	dialog_player.cpp
	dialog_player.hpp
	dragon.cpp
	encounters.cpp
	fights.cpp
	game.cpp
	game.hpp
	item_motion.cpp
	items.cpp
	magic.cpp
	packets.cpp
	packets.hpp
	paths.cpp
	records.hpp
	save_file.cpp
	save_version.hpp
	saves.cpp
	skills.cpp
	story_calls.cpp
	traps.cpp
	visitors.cpp
	visitors.hpp
	workshops.cpp
)
target_include_directories(game PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(game PUBLIC formats model rpg world sim story PRIVATE engine_options)
