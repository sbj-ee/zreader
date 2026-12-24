# zreader_audio: read-aloud playback through Qt Multimedia. Optional, so builds without it still work.
add_library(zreader_audio STATIC
  QtAudioOutput.cpp QtAudioOutput.hpp
)
target_include_directories(zreader_audio PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(zreader_audio PUBLIC zreader_core Qt6::Multimedia)
zreader_set_warnings(zreader_audio)
