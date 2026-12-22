cmake_minimum_required(VERSION 3.16)

# On macOS the Xcode Command Line Tools in this environment ship an incomplete libc++ header set
# (`<cmath>` is not found by /usr/bin/c++); Homebrew LLVM provides a complete C++17 toolchain and matching
# ASan/UBSan runtimes. Prefer it unless the caller passed an explicit compiler.
if(NOT DEFINED CMAKE_C_COMPILER AND EXISTS "/opt/homebrew/opt/llvm/bin/clang")
  set(CMAKE_C_COMPILER "/opt/homebrew/opt/llvm/bin/clang")
endif()
if(NOT DEFINED CMAKE_CXX_COMPILER AND EXISTS "/opt/homebrew/opt/llvm/bin/clang++")
  set(CMAKE_CXX_COMPILER "/opt/homebrew/opt/llvm/bin/clang++")
endif()

project(booka11y_bridge VERSION 1.0.0 LANGUAGES C CXX)

# ----------------------------------------------------------------------------- options
option(BOOKA11Y_BUILD_WASM "Also build the WASI CLI and browser reactor with wasi-sdk" ON)
set(WASI_SDK "" CACHE PATH "Path to wasi-sdk (defaults to $ENV{WASI_SDK}, then a sibling discovery_track_k download, then /opt/wasi-sdk)")
set(LIBXML2_PREFIX "" CACHE PATH "Prefix of a libxml2 install providing xmlschemas.h + libxml2 (defaults to $ENV{LIBXML_PREFIX} or Homebrew)")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 11)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# Everything is single-threaded by policy; keep optimisation deterministic and warnings useful.
add_compile_options(-Wall -Wextra -Wno-unused-function -Wno-unused-variable -Wno-unused-parameter)

# ----------------------------------------------------------------------------- libxml2 (native XSD only)
if(NOT LIBXML2_PREFIX)
  if(DEFINED ENV{LIBXML_PREFIX})
    set(LIBXML2_PREFIX "$ENV{LIBXML_PREFIX}")
  elseif(EXISTS "/opt/homebrew/opt/libxml2/include/libxml2/libxml/xmlschemas.h")
    set(LIBXML2_PREFIX "/opt/homebrew/opt/libxml2")
  elseif(EXISTS "/usr/local/opt/libxml2/include/libxml2/libxml/xmlschemas.h")
    set(LIBXML2_PREFIX "/usr/local/opt/libxml2")
  endif()
endif()

find_path(LIBXML2_INCLUDE_DIR libxml/xmlschemas.h
  HINTS "${LIBXML2_PREFIX}" ENV LIBXML_PREFIX
  PATH_SUFFIXES include/libxml2 include
  REQUIRED)
find_library(LIBXML2_LIBRARY NAMES xml2 libxml2
  HINTS "${LIBXML2_PREFIX}" ENV LIBXML_PREFIX
  PATH_SUFFIXES lib lib64
  REQUIRED)
message(STATUS "libxml2: ${LIBXML2_LIBRARY} (headers: ${LIBXML2_INCLUDE_DIR})")

# ----------------------------------------------------------------------------- native CLI
add_executable(booka11y
  engine/main.cpp
  engine/audit.cpp
  engine/onix.cpp
  engine/epub.cpp
  engine/zip.cpp
  engine/xml.cpp
  engine/xsd_native.cpp
  engine/miniz.c)
target_include_directories(booka11y PRIVATE engine "${LIBXML2_INCLUDE_DIR}")
target_compile_definitions(booka11y PRIVATE MINIZ_NO_TIME)
target_link_libraries(booka11y PRIVATE "${LIBXML2_LIBRARY}")
if(APPLE)
  # make the built binary runnable without DYLD_LIBRARY_PATH when linked against Homebrew libxml2
  get_filename_component(LIBXML2_LIB_DIR "${LIBXML2_LIBRARY}" DIRECTORY)
  set_target_properties(booka11y PROPERTIES BUILD_RPATH "${LIBXML2_LIB_DIR}")
endif()

# ----------------------------------------------------------------------------- optional WASI / browser reactor
if(BOOKA11Y_BUILD_WASM)
  if(NOT WASI_SDK AND DEFINED ENV{WASI_SDK})
    set(WASI_SDK "$ENV{WASI_SDK}")
  endif()
  if(NOT WASI_SDK)
    get_filename_component(_parent "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
    set(_guess "${_parent}/discovery_track_k/downloads/wasi/wasi-sdk-35.0-arm64-macos")
    if(EXISTS "${_guess}/share/wasi-sysroot")
      set(WASI_SDK "${_guess}")
    elseif(EXISTS "/opt/wasi-sdk/share/wasi-sysroot")
      set(WASI_SDK "/opt/wasi-sdk")
    endif()
  endif()
  if(WASI_SDK AND EXISTS "${WASI_SDK}/share/wasi-sysroot")
    set(S "${WASI_SDK}/share/wasi-sysroot")
    set(WFLAGS --target=wasm32-wasip1 --sysroot=${S} -isystem ${S}/include/wasm32-wasip1 -fno-exceptions
               -L${S}/lib/wasm32-wasip1/noeh -O3 -std=c++17 -DNDEBUG -Wall -Wextra -Wno-unused-function
               -Wno-unused-variable -Wno-unused-parameter)
    set(CORE engine/audit.cpp engine/onix.cpp engine/epub.cpp engine/zip.cpp engine/xml.cpp)
    set(WASM_OUT "${CMAKE_BINARY_DIR}/wasm")
    add_custom_command(
      OUTPUT "${WASM_OUT}/miniz.o"
      COMMAND ${CMAKE_COMMAND} -E make_directory "${WASM_OUT}"
      COMMAND "${WASI_SDK}/bin/clang" --target=wasm32-wasip1 --sysroot=${S} -isystem ${S}/include/wasm32-wasip1
              -O3 -DNDEBUG -DMINIZ_NO_TIME -c "${CMAKE_CURRENT_SOURCE_DIR}/engine/miniz.c" -o "${WASM_OUT}/miniz.o"
      DEPENDS engine/miniz.c engine/miniz.h
      VERBATIM)
    add_custom_command(
      OUTPUT "${WASM_OUT}/booka11y.wasm"
      COMMAND "${WASI_SDK}/bin/clang++" ${WFLAGS} -Wl,-z,stack-size=8388608 -Wl,--strip-debug
              -o "${WASM_OUT}/booka11y.wasm"
              "${CMAKE_CURRENT_SOURCE_DIR}/engine/main.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/engine/xsd_stub.cpp"
              "${CMAKE_CURRENT_SOURCE_DIR}/engine/audit.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/engine/onix.cpp"
              "${CMAKE_CURRENT_SOURCE_DIR}/engine/epub.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/engine/zip.cpp"
              "${CMAKE_CURRENT_SOURCE_DIR}/engine/xml.cpp" "${WASM_OUT}/miniz.o"
      DEPENDS engine/main.cpp engine/xsd_stub.cpp engine/audit.cpp engine/onix.cpp engine/epub.cpp
              engine/zip.cpp engine/xml.cpp "${WASM_OUT}/miniz.o"
      VERBATIM)
    add_custom_command(
      OUTPUT "${WASM_OUT}/booka11y_reactor.wasm"
      COMMAND "${WASI_SDK}/bin/clang++" ${WFLAGS} -mexec-model=reactor -Wl,-z,stack-size=8388608 -Wl,--strip-debug
              -Wl,--export=bn_abi_version -Wl,--export=bn_engine_version -Wl,--export=bn_alloc
              -Wl,--export=bn_free -Wl,--export=bn_out_ptr -Wl,--export=bn_out_len -Wl,--export=bn_audit
              -Wl,--export=bn_rules -Wl,--export-memory
              -o "${WASM_OUT}/booka11y_reactor.wasm"
              "${CMAKE_CURRENT_SOURCE_DIR}/engine/wasm_api.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/engine/audit.cpp"
              "${CMAKE_CURRENT_SOURCE_DIR}/engine/onix.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/engine/epub.cpp"
              "${CMAKE_CURRENT_SOURCE_DIR}/engine/zip.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/engine/xml.cpp"
              "${WASM_OUT}/miniz.o"
      DEPENDS engine/wasm_api.cpp engine/audit.cpp engine/onix.cpp engine/epub.cpp engine/zip.cpp engine/xml.cpp
              "${WASM_OUT}/miniz.o"
      VERBATIM)
    add_custom_target(booka11y_wasm ALL DEPENDS "${WASM_OUT}/booka11y.wasm" "${WASM_OUT}/booka11y_reactor.wasm")
    message(STATUS "wasi-sdk: ${WASI_SDK} (building booka11y.wasm + booka11y_reactor.wasm)")
  else()
    message(STATUS "wasi-sdk not found (set -DWASI_SDK=... or env WASI_SDK); skipping WASM targets")
  endif()
endif()

# ----------------------------------------------------------------------------- install / package
include(GNUInstallDirs)
install(TARGETS booka11y RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(DIRECTORY schemas DESTINATION "${CMAKE_INSTALL_DATADIR}/booka11y-bridge")
install(DIRECTORY web DESTINATION "${CMAKE_INSTALL_DATADIR}/booka11y-bridge")
install(FILES README.md LICENSE SECURITY.md PRIVACY.md THIRD_PARTY_NOTICES.md
        DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/booka11y-bridge")
