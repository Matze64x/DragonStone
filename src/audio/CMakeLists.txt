FetchContent_Declare(ogg
	GIT_REPOSITORY https://github.com/xiph/ogg.git
	GIT_TAG be05b13e98b048f0b5a0f5fa8ce514d56db5f822 # v1.3.6
	EXCLUDE_FROM_ALL
	SYSTEM
)
FetchContent_Declare(vorbis
	GIT_REPOSITORY https://github.com/xiph/vorbis.git
	GIT_TAG 0657aee69dec8508a0011f47f3b69d7538e9d262 # v1.3.7
	SOURCE_SUBDIR nothing
	SYSTEM
)
set(INSTALL_DOCS OFF CACHE BOOL "" FORCE)
set(INSTALL_PKG_CONFIG_MODULE OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(ogg vorbis)
# only what unpacks, without its own project, which looks for an installed Ogg
set(VORBIS_SOURCES mdct smallft block envelope window lsp lpc analysis synthesis psy info floor1 floor0 res0 mapping0 registry codebook sharedbook lookup bitrate)
list(TRANSFORM VORBIS_SOURCES PREPEND "${vorbis_SOURCE_DIR}/lib/")
list(TRANSFORM VORBIS_SOURCES APPEND ".c")
add_library(vorbis_decoder STATIC ${VORBIS_SOURCES})
target_include_directories(vorbis_decoder SYSTEM PUBLIC "${vorbis_SOURCE_DIR}/include" PRIVATE "${vorbis_SOURCE_DIR}/lib")
target_link_libraries(vorbis_decoder PUBLIC ogg)

add_library(audio STATIC
	codebooks.cpp
	codebooks.hpp
	mixer.cpp
	mixer.hpp
	sound_decoder.cpp
	sound_decoder.hpp
)
target_include_directories(audio PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(audio PUBLIC formats glm::glm PRIVATE vorbis_decoder engine_options)
