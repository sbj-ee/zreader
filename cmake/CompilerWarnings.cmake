# Warning flags for zreader's own targets.
#   -DZREADER_WERROR=ON   treat warnings as errors (off by default so a newer
#                         compiler doesn't break a build)
option(ZREADER_WERROR "Treat compiler warnings in zreader's own targets as errors" OFF)

function(zreader_set_warnings target)
  # C++ only: the one C file (third_party/tweetnacl) is vendored as is and not held to these flags.
  target_compile_options(${target} PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Wold-style-cast
    -Wcast-align -Wunused -Woverloaded-virtual -Wnull-dereference>)
  if(ZREADER_WERROR)
    target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-Werror>)
  endif()
endfunction()
