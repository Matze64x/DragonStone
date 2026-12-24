add_library(model STATIC
	animation.cpp
	animation.hpp
	character_library.cpp
	character_library.hpp
	loader.cpp
	loader.hpp
	model.cpp
	model.hpp
	particles.cpp
	particles.hpp
	texture_cache.cpp
	texture_cache.hpp
)
target_include_directories(model PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(model PUBLIC formats glm::glm PRIVATE engine_options)
