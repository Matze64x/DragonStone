include(FetchContent)
# only the library, compiled in a way that fits the rest of the program
set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "" FORCE)
set(CPP_EXCEPTIONS_ENABLED ON CACHE BOOL "" FORCE)
set(CPP_RTTI_ENABLED ON CACHE BOOL "" FORCE)
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
set(ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
FetchContent_Declare(jolt
	GIT_REPOSITORY https://github.com/jrouwe/JoltPhysics.git
	GIT_TAG cf16769bb0ede9c45d57d06068ff0689e9702f5c # v5.7.0
	SOURCE_SUBDIR Build
	SYSTEM
)
FetchContent_MakeAvailable(jolt)

add_library(sim STATIC
	collision.cpp
	collision.hpp
	level_collision.cpp
	level_collision.hpp
	simulation.cpp
	simulation.hpp
)
target_include_directories(sim PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(sim PUBLIC glm::glm world PRIVATE Jolt engine_options)
