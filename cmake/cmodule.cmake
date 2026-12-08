# cmodule 3.0.8: builds dependencies from source as part of the build.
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
  URL https://github.com/scapix-com/cmodule/releases/download/v3.0.8/cmodule-3.0.8.tar.gz
  URL_HASH SHA256=3e3ceda2fb1ec0dcb8cbb966b1c5de7614a4f13b240b9d5d09c7afb87f05a68e
)
FetchContent_MakeAvailable(cmodule)
