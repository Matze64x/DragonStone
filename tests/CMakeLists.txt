include(FetchContent)
FetchContent_Declare(Catch2
	GIT_REPOSITORY https://github.com/catchorg/Catch2.git
	GIT_TAG 08092139210881f01a34e60c5f2fd6afa0ea4024 # v3.16.1
	SYSTEM
)
FetchContent_MakeAvailable(Catch2)
list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
include(Catch)

add_executable(formats_tests
	formats/archive_writer.cpp
	formats/archive_writer.hpp
	formats/byte_writer.cpp
	formats/byte_writer.hpp
	formats/character_catalog_tests.cpp
	formats/damage.hpp
	formats/game_files_tests.cpp
	formats/gamebryo_file_tests.cpp
	formats/gamebryo_writer.cpp
	formats/gamebryo_writer.hpp
	formats/gfx_tests.cpp
	formats/initial_save_tests.cpp
	formats/kfm_tests.cpp
	formats/nif_tests.cpp
	formats/nif_writer.cpp
	formats/nif_writer.hpp
	formats/osiris_tests.cpp
	formats/physics_scene_tests.cpp
	formats/spt_tests.cpp
	formats/spt_writer.cpp
	formats/spt_writer.hpp
	formats/texel_tests.cpp
	formats/xml_document_tests.cpp
	formats/xml_writer.cpp
	formats/xml_writer.hpp
	parallel/parallel_tests.cpp
)
target_include_directories(formats_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(formats_tests PRIVATE formats libdeflate_static engine_options Catch2::Catch2WithMain)
catch_discover_tests(formats_tests)

add_executable(model_tests
	formats/archive_writer.cpp
	formats/archive_writer.hpp
	formats/byte_writer.cpp
	formats/byte_writer.hpp
	formats/gamebryo_writer.cpp
	formats/gamebryo_writer.hpp
	formats/nif_writer.cpp
	formats/nif_writer.hpp
	model/model_tests.cpp
	model/particle_tests.cpp
)
target_include_directories(model_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(model_tests PRIVATE model libdeflate_static engine_options Catch2::Catch2WithMain)
catch_discover_tests(model_tests)

add_executable(world_tests
	formats/archive_writer.cpp
	formats/archive_writer.hpp
	formats/byte_writer.cpp
	formats/byte_writer.hpp
	formats/gamebryo_writer.cpp
	formats/gamebryo_writer.hpp
	formats/nif_writer.cpp
	formats/nif_writer.hpp
	formats/xml_writer.cpp
	formats/spt_writer.cpp
	formats/spt_writer.hpp
	formats/xml_writer.hpp
	world/contents_tests.cpp
	world/level_tests.cpp
	world/map_tests.cpp
	world/vegetation_tests.cpp
)
target_include_directories(world_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(world_tests PRIVATE world libdeflate_static engine_options Catch2::Catch2WithMain)
catch_discover_tests(world_tests)

add_executable(sim_tests
	sim/characters_tests.cpp
	sim/navigation_tests.cpp
	sim/script_host_tests.cpp
	sim/simulation_tests.cpp
	sim/test_level.hpp
)
target_include_directories(sim_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(sim_tests PRIVATE sim engine_options Catch2::Catch2WithMain)
catch_discover_tests(sim_tests)

add_executable(net_tests
	net/net_tests.cpp
)
target_link_libraries(net_tests PRIVATE net engine_options Catch2::Catch2WithMain)
catch_discover_tests(net_tests)

add_executable(story_tests
	story/story_machine_tests.cpp
)
target_link_libraries(story_tests PRIVATE story engine_options Catch2::Catch2WithMain)
catch_discover_tests(story_tests)

add_executable(game_tests
	formats/archive_writer.cpp
	formats/archive_writer.hpp
	formats/byte_writer.cpp
	formats/byte_writer.hpp
	formats/gamebryo_writer.cpp
	formats/gamebryo_writer.hpp
	formats/nif_writer.cpp
	formats/nif_writer.hpp
	formats/xml_writer.cpp
	formats/xml_writer.hpp
	game/dialog_player_tests.cpp
	game/game_tests.cpp
	game/test_game.hpp
)
target_include_directories(game_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(game_tests PRIVATE game libdeflate_static engine_options Catch2::Catch2WithMain)
catch_discover_tests(game_tests)

add_executable(coop_tests
	coop/coop_tests.cpp
	formats/archive_writer.cpp
	formats/archive_writer.hpp
	formats/byte_writer.cpp
	formats/byte_writer.hpp
	formats/gamebryo_writer.cpp
	formats/gamebryo_writer.hpp
	formats/nif_writer.cpp
	formats/nif_writer.hpp
	formats/xml_writer.cpp
	formats/xml_writer.hpp
	game/test_game.hpp
)
target_include_directories(coop_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(coop_tests PRIVATE coop libdeflate_static engine_options Catch2::Catch2WithMain)
catch_discover_tests(coop_tests)

add_executable(rpg_tests
	rpg/rpg_tests.cpp
)
target_link_libraries(rpg_tests PRIVATE rpg engine_options Catch2::Catch2WithMain)
catch_discover_tests(rpg_tests)

add_executable(audio_tests
	audio/audio_tests.cpp
	formats/byte_writer.cpp
	formats/byte_writer.hpp
)
target_include_directories(audio_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(audio_tests PRIVATE audio engine_options Catch2::Catch2WithMain)
catch_discover_tests(audio_tests)

add_executable(update_tests
	update/manifest_tests.cpp
)
target_link_libraries(update_tests PRIVATE update engine_options Catch2::Catch2WithMain)
catch_discover_tests(update_tests)
