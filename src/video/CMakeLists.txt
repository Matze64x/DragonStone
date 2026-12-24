add_library(video STATIC
	video_reader.hpp
)
if (WIN32)
	target_sources(video PRIVATE video_reader_windows.cpp)
	target_link_libraries(video PRIVATE mfplat mfreadwrite mfuuid ole32 delayimp)
	# not every edition of Windows has these, and the program has to start without them
	target_link_options(video INTERFACE /DELAYLOAD:mfplat.dll /DELAYLOAD:mfreadwrite.dll)
else()
	target_sources(video PRIVATE video_reader_other.cpp)
endif()
target_include_directories(video PUBLIC "${PROJECT_SOURCE_DIR}/src")
target_link_libraries(video PRIVATE engine_options)
