message(STATUS "Will build opus with FARGAN")

# A release tarball comes with configure and the model data. A git snapshot
# has neither: autogen.sh makes configure, and downloads the model data.
# Without maintainer mode, the build never tries to rerun automake, which a
# copied source directory's timestamps would otherwise set off.
set(CONFIGURE_COMMAND sh -c "test -f configure || ./autogen.sh" && ./configure --disable-maintainer-mode --with-pic --enable-osce --enable-dred --disable-shared --disable-doc --disable-extra-programs)

if (CMAKE_CROSSCOMPILING)
set(CONFIGURE_COMMAND ${CONFIGURE_COMMAND} --host=${CMAKE_C_COMPILER_TARGET} --target=${CMAKE_C_COMPILER_TARGET})
endif (CMAKE_CROSSCOMPILING)

# Opus is built from its release tarball, which has everything the build
# needs, so building rade needs no network once the tarball's here. To build
# offline (e.g. for a distribution package), point OPUS_URL at a local copy
# of the tarball, or at a directory it's been unpacked into:
#
#   -DOPUS_URL=/path/to/opus-1.6.1.tar.gz   (or /path/to/opus-1.6.1/)
#
# The default download is checked against the release's SHA-256; for any
# other OPUS_URL, pass OPUS_URL_HASH (e.g. SHA256=...) to check it.
set(RADE_OPUS_VERSION 1.6.1)
set(RADE_OPUS_SHA256 6ffcb593207be92584df15b32466ed64bbec99109f007c82205f0194572411a1)
if (NOT DEFINED OPUS_URL)
set(OPUS_URL https://downloads.xiph.org/releases/opus/opus-${RADE_OPUS_VERSION}.tar.gz)
set(OPUS_URL_HASH SHA256=${RADE_OPUS_SHA256})
endif (NOT DEFINED OPUS_URL)
message(STATUS "Using Opus from ${OPUS_URL}")
if (DEFINED OPUS_URL_HASH)
set(OPUS_URL_HASH_ARGS URL_HASH ${OPUS_URL_HASH})
endif ()

# Raises MAX_CONV_INPUTS_ALL in dnn/nnet.c for the RADE V2 decoder.
set(OPUS_PATCH_COMMAND ${CMAKE_COMMAND} -P ${CMAKE_CURRENT_LIST_DIR}/PatchOpus.cmake)

include(ExternalProject)
if(APPLE AND BUILD_OSX_UNIVERSAL)
# Opus ./configure doesn't behave properly when built as a universal binary;
# build it twice and use lipo to create a universal libopus.a instead.
ExternalProject_Add(build_opus_x86
    DOWNLOAD_EXTRACT_TIMESTAMP YES
    BUILD_IN_SOURCE 1
    PATCH_COMMAND ${OPUS_PATCH_COMMAND}
    CONFIGURE_COMMAND ${CONFIGURE_COMMAND} --host=x86_64-apple-darwin --target=x86_64-apple-darwin CFLAGS=-arch\ x86_64\ -O2\ -mmacosx-version-min=10.11
    BUILD_COMMAND $(MAKE)
    INSTALL_COMMAND ""
    URL ${OPUS_URL}
    ${OPUS_URL_HASH_ARGS}
)
ExternalProject_Add(build_opus_arm
    DOWNLOAD_EXTRACT_TIMESTAMP YES
    BUILD_IN_SOURCE 1
    PATCH_COMMAND ${OPUS_PATCH_COMMAND}
    CONFIGURE_COMMAND ${CONFIGURE_COMMAND} --host=aarch64-apple-darwin --target=aarch64-apple-darwin CFLAGS=-arch\ arm64\ -O2\ -mmacosx-version-min=10.11
    BUILD_COMMAND $(MAKE)
    INSTALL_COMMAND ""
    URL ${OPUS_URL}
    ${OPUS_URL_HASH_ARGS}
)

ExternalProject_Get_Property(build_opus_arm BINARY_DIR)
ExternalProject_Get_Property(build_opus_arm SOURCE_DIR)
set(OPUS_ARM_BINARY_DIR ${BINARY_DIR})
ExternalProject_Get_Property(build_opus_x86 BINARY_DIR)
set(OPUS_X86_BINARY_DIR ${BINARY_DIR})

add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/libopus${CMAKE_STATIC_LIBRARY_SUFFIX}
    COMMAND lipo ${OPUS_ARM_BINARY_DIR}/.libs/libopus${CMAKE_STATIC_LIBRARY_SUFFIX} ${OPUS_X86_BINARY_DIR}/.libs/libopus${CMAKE_STATIC_LIBRARY_SUFFIX} -output ${CMAKE_CURRENT_BINARY_DIR}/libopus${CMAKE_STATIC_LIBRARY_SUFFIX} -create
    DEPENDS build_opus_arm build_opus_x86)

add_custom_target(
    libopus.a
    DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/libopus${CMAKE_STATIC_LIBRARY_SUFFIX})

include_directories(${SOURCE_DIR}/dnn ${SOURCE_DIR}/celt ${SOURCE_DIR}/include ${SOURCE_DIR})

add_library(opus STATIC IMPORTED)
add_dependencies(opus libopus.a)
set_target_properties(opus PROPERTIES
    IMPORTED_LOCATION "${CMAKE_CURRENT_BINARY_DIR}/libopus${CMAKE_STATIC_LIBRARY_SUFFIX}"
)

else(APPLE AND BUILD_OSX_UNIVERSAL)

# Disable Opus CPU feature detection when crosscompiling for ARM due to
# compiler issues building Windows for ARM version.
if (CMAKE_CROSSCOMPILING AND CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64")
set(CONFIGURE_COMMAND ${CONFIGURE_COMMAND} --disable-rtcd)
endif (CMAKE_CROSSCOMPILING AND CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64")

ExternalProject_Add(build_opus
    DOWNLOAD_EXTRACT_TIMESTAMP YES
    BUILD_IN_SOURCE 1
    PATCH_COMMAND ${OPUS_PATCH_COMMAND}
    CONFIGURE_COMMAND ${CONFIGURE_COMMAND}
    BUILD_COMMAND $(MAKE)
    INSTALL_COMMAND ""
    URL ${OPUS_URL}
    ${OPUS_URL_HASH_ARGS}
)

ExternalProject_Get_Property(build_opus BINARY_DIR)
ExternalProject_Get_Property(build_opus SOURCE_DIR)
add_library(opus STATIC IMPORTED)
add_dependencies(opus build_opus)

set_target_properties(opus PROPERTIES
    IMPORTED_LOCATION "${BINARY_DIR}/.libs/libopus${CMAKE_STATIC_LIBRARY_SUFFIX}"
    IMPORTED_IMPLIB   "${BINARY_DIR}/.libs/libopus${CMAKE_STATIC_LIBRARY_SUFFIX}"
)

include_directories(${SOURCE_DIR}/dnn ${SOURCE_DIR}/celt ${SOURCE_DIR}/include ${SOURCE_DIR})
endif(APPLE AND BUILD_OSX_UNIVERSAL)
