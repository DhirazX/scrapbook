if(APPLE) # made into a .dmg by macos/package.sh, and put in place by hand
    install(TARGETS scrapbook BUNDLE DESTINATION .)
    return()
endif()

include(GNUInstallDirs)

install(TARGETS scrapbook RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# Filled in at install time, so `cmake --install --prefix` also gets a correct path.
install(CODE "
    get_filename_component(SCRAPBOOK_EXEC
        \"${CMAKE_INSTALL_BINDIR}/scrapbook\" ABSOLUTE BASE_DIR \"\${CMAKE_INSTALL_PREFIX}\") # Nix gives a whole path
    configure_file(\"${CMAKE_CURRENT_LIST_DIR}/scrapbook.desktop.in\"
        \"${CMAKE_CURRENT_BINARY_DIR}/scrapbook.desktop\" @ONLY)
")
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/scrapbook.desktop
    DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES ${CMAKE_CURRENT_LIST_DIR}/scrapbook.svg
    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES
    ${PROJECT_SOURCE_DIR}/LICENSE
    ${PROJECT_SOURCE_DIR}/assets/fonts/Excalifont-OFL.txt
    ${PROJECT_SOURCE_DIR}/assets/fonts/LiberationSerif-OFL.txt
    ${PROJECT_SOURCE_DIR}/assets/fonts/FantasqueSansMNerdFont-OFL.txt
    DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/scrapbook)
install(FILES ${PROJECT_SOURCE_DIR}/src/third_party/toml++/LICENSE
    DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/scrapbook RENAME tomlplusplus-MIT.txt)

add_custom_target(uninstall
    COMMAND ${CMAKE_COMMAND} -DPREFIX=${CMAKE_INSTALL_PREFIX} -P ${CMAKE_CURRENT_LIST_DIR}/uninstall.cmake
    VERBATIM)
