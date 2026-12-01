find_path(SOXR_INCLUDE_DIR NAMES soxr.h REQUIRED)
find_library(SOXR_LIBRARY NAMES soxr REQUIRED)

add_executable(probe-soxr main.cpp)
target_include_directories(probe-soxr PRIVATE ${SOXR_INCLUDE_DIR})
target_link_libraries(probe-soxr PRIVATE ${SOXR_LIBRARY})
target_compile_features(probe-soxr PRIVATE cxx_std_20)
