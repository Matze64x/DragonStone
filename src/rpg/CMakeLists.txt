add_library(rpg STATIC
	combat.cpp
	combat.hpp
	crafting.cpp
	crafting.hpp
	creature.cpp
	creature.hpp
	equipment.cpp
	equipment.hpp
	hero.cpp
	hero.hpp
	inventory.cpp
	inventory.hpp
	random.hpp
	skills.cpp
	skills.hpp
	treasure.cpp
	treasure.hpp
)
target_include_directories(rpg PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(rpg PUBLIC world PRIVATE engine_options)
