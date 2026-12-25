add_executable(engine
	character_scene.cpp
	character_scene.hpp
	character_view.cpp
	cheat_window.cpp
	cheat_window.hpp
	character_view.hpp
	console.cpp
	console.hpp
	crash_report.cpp
	crash_report.hpp
	fly_camera.cpp
	fly_camera.hpp
	creation_window.cpp
	workshop_window.cpp
	dialog_gestures.cpp
	dialog_gestures.hpp
	effect_scene.cpp
	effect_scene.hpp
	game_sounds.cpp
	game_sounds.hpp
	game_ui.cpp
	game_ui.hpp
	game_view.cpp
	game_view.hpp
	input_script.cpp
	input_script.hpp
	installation.cpp
	installation.hpp
	join_view.cpp
	join_view.hpp
	key_bindings.cpp
	key_bindings.hpp
	level_scene.cpp
	level_scene.hpp
	level_viewer.cpp
	level_viewer.hpp
	main.cpp
	main_menu.hpp
	map_window.cpp
	menu_screen.cpp
	menu_screen.hpp
	model_viewer.cpp
	model_viewer.hpp
	options.cpp
	own_effects.cpp
	own_effects.hpp
	options.hpp
	options_panel.cpp
	options_panel.hpp
	orbit_camera.cpp
	orbit_camera.hpp
	particle_scene.cpp
	particle_scene.hpp
	save_list.cpp
	save_list.hpp
	save_store.cpp
	save_store.hpp
	settings.cpp
	settings.hpp
	shared_view.cpp
	skill_window.cpp
	sound_player.cpp
	sound_player.hpp
	stage.hpp
	updates.cpp
	updates.hpp
	version_note.cpp
	version_note.hpp
	video_player.cpp
	video_player.hpp
	viewer.hpp
	windows.cpp
)
target_link_libraries(engine PRIVATE audio coop formats game model render sim update video world engine_options)
set_target_properties(engine PROPERTIES OUTPUT_NAME "${ENGINE_ID}")
configure_file(product.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/include/app/product.hpp" @ONLY)
target_include_directories(engine PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/include")
if (WIN32)
	if (ENGINE_ICON)
		set(ENGINE_ICON_RESOURCE "1 ICON \"${ENGINE_ICON}\"")
	endif()
	configure_file(product.rc.in "${CMAKE_CURRENT_BINARY_DIR}/product.rc" @ONLY)
	target_sources(engine PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/product.rc")
	if (ENGINE_ICON)
		# which the build wouldn't notice by itself
		set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/product.rc" PROPERTIES OBJECT_DEPENDS "${ENGINE_ICON}")
	endif()
	# no console window, but still the usual main()
	set_target_properties(engine PROPERTIES WIN32_EXECUTABLE ON)
	if (MSVC)
		target_link_options(engine PRIVATE /ENTRY:mainCRTStartup)
		target_link_libraries(engine PRIVATE dbghelp)
		target_sources(engine PRIVATE "${PROJECT_SOURCE_DIR}/src/utf8.manifest")
	endif()
	# vkte is static, but its dependencies may come as DLLs
	add_custom_command(
		TARGET engine POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:engine> $<TARGET_FILE_DIR:engine>
		COMMAND_EXPAND_LISTS
	)
endif()
if (ENGINE_SANITIZE AND NOT MSVC)
	target_sources(engine PRIVATE sanitizer_support.cpp)
endif()
