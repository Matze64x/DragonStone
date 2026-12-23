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

set(RECASTNAVIGATION_DEMO OFF CACHE BOOL "" FORCE)
set(RECASTNAVIGATION_TESTS OFF CACHE BOOL "" FORCE)
set(RECASTNAVIGATION_EXAMPLES OFF CACHE BOOL "" FORCE)
FetchContent_Declare(recastnavigation
	GIT_REPOSITORY https://github.com/recastnavigation/recastnavigation.git
	GIT_TAG 6dc1667f580357e8a2154c28b7867bea7e8ad3a7 # v1.6.0
	EXCLUDE_FROM_ALL
	SYSTEM
)
# it still asks for a version of CMake that newer ones refuse
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
FetchContent_MakeAvailable(recastnavigation)
unset(CMAKE_POLICY_VERSION_MINIMUM)

FetchContent_Declare(lua
	URL https://www.lua.org/ftp/lua-5.1.5.tar.gz
	URL_HASH SHA256=2640fc56a795f29d28ef15e13c34a47e223960b0240e8cb0a82d9b0738695333
)
FetchContent_MakeAvailable(lua)
# without what reaches out of the program: files, other libraries and the system
set(LUA_SOURCES lapi lauxlib lbaselib lcode ldebug ldo ldump lfunc lgc llex lmathlib lmem lobject lopcodes lparser lstate lstring lstrlib ltable ltablib ltm lundump lvm lzio)
list(TRANSFORM LUA_SOURCES PREPEND "${lua_SOURCE_DIR}/src/")
list(TRANSFORM LUA_SOURCES APPEND ".c")
add_library(lua STATIC ${LUA_SOURCES})
# As C++, its errors are exceptions, which clean up our functions on their way.
set_source_files_properties(${LUA_SOURCES} PROPERTIES LANGUAGE CXX)
target_include_directories(lua SYSTEM PUBLIC "${lua_SOURCE_DIR}/src")

add_library(sim STATIC
	animation_facts.cpp
	animation_facts.hpp
	characters.cpp
	characters.hpp
	collision.cpp
	collision.hpp
	fights.cpp
	geometry.cpp
	geometry.hpp
	navigation.cpp
	navigation.hpp
	script_host.cpp
	script_host.hpp
	script_values.hpp
	simulation.cpp
	simulation.hpp
	time.hpp
)
target_include_directories(sim PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(sim PUBLIC glm::glm rpg world PRIVATE Jolt Recast Detour lua engine_options)
