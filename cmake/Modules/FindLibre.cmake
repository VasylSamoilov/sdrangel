# Find libre (https://github.com/baresip/re): SIP, SDP, RTP and G.711 for the
# Cellular feature's SIP connection.
#
# LIBRE_DIR, if set, is an installation to search first. pkg-config verifies
# the minimum supported version (older releases have another API).
#
#  LIBRE_FOUND        - libre >= 4.13.0 found
#  LIBRE_INCLUDE_DIRS - the directory of re.h
#  LIBRE_LIBRARIES    - the library and, for a static one, what it needs

if (NOT LIBRE_FOUND)
    find_package(PkgConfig QUIET)
    if (NOT PKG_CONFIG_FOUND)
        message(STATUS "libre support disabled: pkg-config is required to verify the libre version.")
        return()
    endif()

    if (LIBRE_DIR)
        message(STATUS "Using LIBRE_DIR: ${LIBRE_DIR}")
        set(ENV{PKG_CONFIG_PATH} "${LIBRE_DIR}/lib/pkgconfig:${LIBRE_DIR}/lib64/pkgconfig:$ENV{PKG_CONFIG_PATH}")
    endif()

    pkg_check_modules(PC_LIBRE QUIET libre>=4.13.0)
    if (NOT PC_LIBRE_FOUND)
        message(STATUS "libre support disabled: libre >= 4.13.0 was not found.")
        return()
    endif()

    find_path(LIBRE_INCLUDE_DIRS
        NAMES re.h
        HINTS ${PC_LIBRE_INCLUDE_DIRS}
        NO_DEFAULT_PATH
    )
    find_library(LIBRE_LIBRARY
        NAMES re re-static
        HINTS ${PC_LIBRE_LIBRARY_DIRS}
        NO_DEFAULT_PATH
    )

    if (LIBRE_INCLUDE_DIRS AND LIBRE_LIBRARY)
        # cached as LIBRE_FOUND is: a configure run again does not search again
        if (LIBRE_LIBRARY MATCHES "\\${CMAKE_STATIC_LIBRARY_SUFFIX}$")
            # a static libre needs its private libraries (resolver, TLS, threads)
            set(LIBRE_LIBRARIES ${LIBRE_LIBRARY} ${PC_LIBRE_STATIC_LDFLAGS} CACHE INTERNAL "libre libraries")
        else()
            set(LIBRE_LIBRARIES ${LIBRE_LIBRARY} CACHE INTERNAL "libre libraries")
        endif()
        set(LIBRE_FOUND TRUE CACHE INTERNAL "libre found")
        message(STATUS "Found libre ${PC_LIBRE_VERSION}: ${LIBRE_INCLUDE_DIRS}, ${LIBRE_LIBRARY}")
    else()
        set(LIBRE_FOUND FALSE CACHE INTERNAL "libre found")
        message(STATUS "libre not found")
    endif()

    include(FindPackageHandleStandardArgs)
    find_package_handle_standard_args(Libre DEFAULT_MSG LIBRE_LIBRARIES LIBRE_INCLUDE_DIRS)
    mark_as_advanced(LIBRE_LIBRARIES LIBRE_INCLUDE_DIRS LIBRE_LIBRARY)
endif (NOT LIBRE_FOUND)
