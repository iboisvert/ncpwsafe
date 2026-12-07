macro(resolve_dependencies)
    include(FetchContent)
    if(NOT MSVC)
        find_package(PkgConfig REQUIRED)
    endif()

    # The forks are pinned to commits, so that building a tag of ncpwsafe always
    # gives the same result. Updating a fork is a change to ncpwsafe: set the new
    # commit here.
    FetchContent_Declare(
        libpwsafe
        GIT_REPOSITORY https://github.com/iboisvert/libpwsafe.git
        GIT_TAG fb4b3c886fe49d09816c86bd87382852afbe71bd
        # URL https://github.com/iboisvert/libpwsafe/archive/refs/heads/main.zip
        # SOURCE_DIR /workspaces/libpwsafe
    )
    set(LIBPWSAFE_BUILD_DOCS OFF CACHE INTERNAL "Disable libpwsafe docs")
    set(LIBPWSAFE_BUILD_TESTS OFF CACHE INTERNAL "Disable libpwsafe tests")
    set(LIBPWSAFE_BUILD_SHARED OFF CACHE INTERNAL "Disable libpwsafe shared lib")
    set(LIBPWSAFE_DEBUG_SANITIZE ${NCPWSAFE_DEBUG_SANITIZE})
    if(NCPWSAFE_STATIC_DEPS)
        # libpwsafe's find_package(OpenSSL) then finds libcrypto.a
        set(OPENSSL_USE_STATIC_LIBS TRUE)
    endif()

    FetchContent_Declare(
        libconfini
        GIT_REPOSITORY https://github.com/iboisvert/libconfini.git
        GIT_TAG 531bd1c7583b2cda9748b07fde92db9e79c42ba7
    )

    FetchContent_MakeAvailable(libpwsafe libconfini)

    # libpwsafe runs clang-tidy on its sources whenever it finds it, with its own checks
    # (-checks= on the command line, which overrides .clang-tidy). Its findings aren't
    # ours to fix, like its compiler warnings, and they would be mixed in with ours
    if(TARGET objlib)
        set_property(TARGET objlib PROPERTY C_CLANG_TIDY "")
    endif()

    if(MSVC)
        resolve_msvc_dependencies()
    else()
        # The wide character libraries are needed to show non-ASCII (UTF-8) text:
        # the others take each byte of a multibyte character as a character of its own
        if(CMAKE_SYSTEM_NAME STREQUAL "OpenBSD")
            set(CURSES_NEED_WIDE TRUE)
            find_package(Curses REQUIRED COMPONENTS form menu panel)
        else()
            pkg_check_modules(NCURSES REQUIRED ncursesw formw menuw panelw)
        endif()
        pkg_check_modules(ICU REQUIRED icu-uc)
        if(USE_GLOG)
            pkg_check_modules(GLOG REQUIRED libglog)
        endif()
        if(NCPWSAFE_STATIC_DEPS)
            find_static_libraries(NCURSES_LINK_LIBRARIES NCURSES)
            find_static_libraries(ICU_LINK_LIBRARIES ICU)
        endif()
    endif()
    add_compile_definitions($<$<BOOL:${GLOG_FOUND}>:HAVE_GLOG>)
endmacro()

# Set `<var>` to the static libraries of the pkg-config modules found with
# pkg_check_modules(<prefix> ...): the full path of each lib<name>.a in the modules'
# --static link flags, for target_link_libraries(). glibc's libraries and the GCC
# runtimes are left as names, so that they stay shared (see NCPWSAFE_STATIC_DEPS).
function(find_static_libraries var prefix)
    set(shared_libs c m dl pthread rt util stdc++ gcc gcc_s)
    set(libs)
    foreach(name IN LISTS ${prefix}_STATIC_LIBRARIES)
        if(name IN_LIST shared_libs)
            list(APPEND libs ${name})
            continue()
        endif()
        find_library(${prefix}_STATIC_${name} NAMES lib${name}.a HINTS ${${prefix}_STATIC_LIBRARY_DIRS})
        if(NOT ${prefix}_STATIC_${name})
            message(FATAL_ERROR "Static library lib${name}.a not found, it is needed for NCPWSAFE_STATIC_DEPS")
        endif()
        list(APPEND libs ${${prefix}_STATIC_${name}})
    endforeach()
    set(${var} ${libs} PARENT_SCOPE)
endfunction()

# Find a library built by vcpkg in both release and debug configurations,
# and set `<var>` to a list suitable for target_link_libraries()
function(find_release_debug_library var)
    include(SelectLibraryConfigurations)
    set(prefix "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")
    find_library(${var}_LIBRARY_RELEASE NAMES ${ARGN}
        PATHS "${prefix}/lib" NO_DEFAULT_PATH)
    find_library(${var}_LIBRARY_DEBUG NAMES ${ARGN}
        PATHS "${prefix}/debug/lib" NO_DEFAULT_PATH)
    select_library_configurations(${var})
    if(NOT ${var}_LIBRARY)
        message(FATAL_ERROR "Library not found: ${ARGN}")
    endif()
    set(${var}_LIBRARY "${${var}_LIBRARY}" PARENT_SCOPE)
endfunction()

# Dependencies for native Windows builds with MSVC and the Windows SDK.
# These are expected to be provided by vcpkg (see vcpkg.json),
# pkg-config is not used.
macro(resolve_msvc_dependencies)
    if(NOT DEFINED VCPKG_INSTALLED_DIR OR NOT DEFINED VCPKG_TARGET_TRIPLET)
        message(FATAL_ERROR
            "MSVC builds require vcpkg, set CMAKE_TOOLCHAIN_FILE to "
            "<vcpkg-root>/scripts/buildsystems/vcpkg.cmake or use a windows CMake preset")
    endif()

    # ncurses, wide character build with the Windows console driver,
    # from the overlay port in vcpkg/ports/ncurses
    find_path(NCURSES_INCLUDE_DIR NAMES ncursesw/ncurses.h REQUIRED)
    set(NCURSES_INCLUDE_DIRS "${NCURSES_INCLUDE_DIR}/ncursesw")
    set(NCURSES_LINK_LIBRARIES)
    # Order matters for static linking: form, menu, and panel depend on ncurses
    foreach(lib IN ITEMS formw menuw panelw ncursesw)
        find_release_debug_library(NCURSES_${lib} ${lib})
        list(APPEND NCURSES_LINK_LIBRARIES ${NCURSES_${lib}_LIBRARY})
    endforeach()

    # getopt_long()
    find_package(getopt CONFIG REQUIRED)
    if(TARGET getopt::getopt_shared)
        set(GETOPT_LINK_LIBRARIES getopt::getopt_shared)
    else()
        set(GETOPT_LINK_LIBRARIES getopt::getopt_static)
    endif()

    find_package(ICU REQUIRED COMPONENTS uc data)
    set(ICU_LINK_LIBRARIES ICU::uc ICU::data)

    if(USE_GLOG)
        find_package(glog CONFIG REQUIRED)
        set(GLOG_FOUND TRUE)
        set(GLOG_LINK_LIBRARIES glog::glog)
    endif()
endmacro()

macro(resolve_test_dependencies)
    find_package(GTest REQUIRED)
endmacro()
