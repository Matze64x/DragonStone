include(FetchContent)
set(LIBDEFLATE_BUILD_SHARED_LIB OFF CACHE BOOL "" FORCE)
set(LIBDEFLATE_BUILD_GZIP OFF CACHE BOOL "" FORCE)
FetchContent_Declare(libdeflate
	GIT_REPOSITORY https://github.com/ebiggers/libdeflate.git
	GIT_TAG d168ceba9e89e6db03f463dfb0b05e1cf5dd2cf3 # v1.27
	SYSTEM
)
FetchContent_MakeAvailable(libdeflate)

add_library(formats STATIC
	byte_reader.cpp
	byte_reader.hpp
	character_catalog.cpp
	character_catalog.hpp
	dds.cpp
	dds.hpp
	error.hpp
	game_files.cpp
	game_files.hpp
	gamebryo_file.cpp
	gamebryo_file.hpp
	gfx_font.cpp
	gfx_font.hpp
	initial_save.cpp
	initial_save.hpp
	kfm.cpp
	kfm.hpp
	nif.cpp
	nif.hpp
	osiris.cpp
	osiris.hpp
	physics_scene.cpp
	physics_scene.hpp
	sound_bank.cpp
	sound_bank.hpp
	sound_objects.cpp
	sound_objects.hpp
	spt.cpp
	spt.hpp
	texel.cpp
	texel.hpp
	text.cpp
	text.hpp
	xml_document.cpp
	xml_document.hpp
)
target_include_directories(formats PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(formats PUBLIC parallel profile PRIVATE libdeflate_static engine_options)
