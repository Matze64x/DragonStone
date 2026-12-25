include(FetchContent)
set(MESHOPT_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(meshoptimizer
	GIT_REPOSITORY https://github.com/zeux/meshoptimizer.git
	GIT_TAG 9e1f07b159d3cb777f1c67ed31fc11fd117986f4 # v1.3
	EXCLUDE_FROM_ALL
	SYSTEM
)
FetchContent_MakeAvailable(meshoptimizer)

add_library(render STATIC
	blending.hpp
	frame_markers.cpp
	frame_markers.hpp
	frustum.hpp
	mesh_data.cpp
	mesh_data.hpp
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
target_link_libraries(render PUBLIC model vkte PRIVATE meshoptimizer engine_options)
target_compile_definitions(render PRIVATE ENGINE_SHADER_DIR="${CMAKE_CURRENT_BINARY_DIR}/shaders")
compile_shaders(render_shaders "${CMAKE_CURRENT_SOURCE_DIR}/shaders" "${CMAKE_CURRENT_BINARY_DIR}/shaders")
add_dependencies(render render_shaders)
# as system headers, so that the engine's warnings don't apply to them
set_target_properties(vkte PROPERTIES SYSTEM ON)
