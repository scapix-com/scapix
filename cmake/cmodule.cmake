# cmodule 3.1.0: builds dependencies from source as part of the build.
# https://www.scapix.com/cmodule
#
# Load via CMAKE_PROJECT_TOP_LEVEL_INCLUDES (e.g. in CMakePresets.json), or:
#   cmake -B build -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=cmake/cmodule.cmake
#
# Upgrade to the latest release:
#   curl -L -o cmake/cmodule.cmake https://github.com/scapix-com/cmodule/releases/latest/download/cmodule.cmake

include(FetchContent)
FetchContent_Declare(
  cmodule
  URL https://github.com/scapix-com/cmodule/releases/download/v3.1.0/cmodule-3.1.0.tar.gz
  URL_HASH SHA256=bec93961bf8f19ce1c0c50e8b53eaf0c1c23cdf55c9bfa697c45c98fe3fc9f0b
)
FetchContent_MakeAvailable(cmodule)
