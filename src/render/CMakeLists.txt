add_library(render STATIC
	blending.hpp
	frustum.hpp
	model_renderer.cpp
	model_renderer.hpp
	particle_renderer.cpp
	particle_renderer.hpp
	renderer.cpp
	renderer.hpp
	screen_renderer.cpp
	screen_renderer.hpp
	shadow_map.cpp
	shadow_map.hpp
	textures.cpp
	textures.hpp
	uploads.cpp
	uploads.hpp
	view.hpp
)
target_include_directories(render PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(render PUBLIC model vkte PRIVATE engine_options)
target_compile_definitions(render PRIVATE ENGINE_SHADER_DIR="${CMAKE_CURRENT_BINARY_DIR}/shaders")
compile_shaders(render_shaders "${CMAKE_CURRENT_SOURCE_DIR}/shaders" "${CMAKE_CURRENT_BINARY_DIR}/shaders")
add_dependencies(render render_shaders)
# as system headers, so that the engine's warnings don't apply to them
set_target_properties(vkte PROPERTIES SYSTEM ON)
