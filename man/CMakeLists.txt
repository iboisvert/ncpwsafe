# The ncpwsafe(1) man page, written in mdoc(7). configure_file() fills in the version.
# Preview it with: man -l build/x64-linux-gcc-debug/man/ncpwsafe.1
# LF line endings: Cygwin's groff (and likely MSYS2's) warns about every CR of
# the CRLF line endings that configure_file() writes on Windows by default
configure_file(ncpwsafe.1.in "${CMAKE_CURRENT_BINARY_DIR}/ncpwsafe.1" @ONLY NEWLINE_STYLE UNIX)

if(NOT WIN32)
    include(GNUInstallDirs)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/ncpwsafe.1" DESTINATION "${CMAKE_INSTALL_MANDIR}/man1")
endif()
