add_library(world STATIC
	characters.cpp
	characters.hpp
	dialogs.cpp
	dialogs.hpp
	effects.cpp
	effects.hpp
	episode.cpp
	episode.hpp
	factions.cpp
	factions.hpp
	item_data.cpp
	item_data.hpp
	items.cpp
	items.hpp
	level.cpp
	level.hpp
	lighting.cpp
	lighting.hpp
	maps.cpp
	maps.hpp
	quests.cpp
	quests.hpp
	skills.cpp
	skills.hpp
	sounds.cpp
	sounds.hpp
	tree_builder.cpp
	tree_builder.hpp
	triggers.cpp
	triggers.hpp
	vegetation.cpp
	vegetation.hpp
	xml_values.cpp
	xml_values.hpp
)
target_include_directories(world PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(world PUBLIC formats model PRIVATE engine_options)
