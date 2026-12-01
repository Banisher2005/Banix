find_program(CARGO_EXECUTABLE cargo REQUIRED)

set(RNNOISE_FFI_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
set(RNNOISE_TARGET_DIR "${CMAKE_CURRENT_BINARY_DIR}/cargo-target")

if(WIN32)
  set(RNNOISE_STATIC_LIB "${RNNOISE_TARGET_DIR}/release/banix_rnnoise.lib")
else()
  set(RNNOISE_STATIC_LIB "${RNNOISE_TARGET_DIR}/release/libbanix_rnnoise.a")
endif()

add_custom_command(
  OUTPUT "${RNNOISE_STATIC_LIB}"
  COMMAND "${CMAKE_COMMAND}" -E env "CARGO_TARGET_DIR=${RNNOISE_TARGET_DIR}"
          "${CARGO_EXECUTABLE}" build --release --locked --manifest-path "${RNNOISE_FFI_DIR}/Cargo.toml"
  DEPENDS "${RNNOISE_FFI_DIR}/Cargo.toml" "${RNNOISE_FFI_DIR}/src/lib.rs"
  COMMENT "Building banix_rnnoise (nnnoiseless BSD-3-Clause) static library"
  VERBATIM
)

add_custom_target(banix_rnnoise_build DEPENDS "${RNNOISE_STATIC_LIB}")

add_library(banix_rnnoise STATIC IMPORTED GLOBAL)
add_dependencies(banix_rnnoise banix_rnnoise_build)
set_target_properties(banix_rnnoise PROPERTIES
  IMPORTED_LOCATION "${RNNOISE_STATIC_LIB}"
  INTERFACE_INCLUDE_DIRECTORIES "${RNNOISE_FFI_DIR}/include"
)

if(WIN32)
  target_link_libraries(banix_rnnoise INTERFACE
    kernel32 ntdll userenv ws2_32 dbghelp synchronization
  )
else()
  target_link_libraries(banix_rnnoise INTERFACE pthread dl m)
endif()
