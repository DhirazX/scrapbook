# Removes exactly what install.cmake puts in place. Journals, boards, their backups
# and the settings file are never touched.
if(NOT PREFIX)
    message(FATAL_ERROR "PREFIX is not set")
endif()
foreach(file
        bin/scrapbook
        share/applications/scrapbook.desktop
        share/icons/hicolor/scalable/apps/scrapbook.svg
        share/licenses/scrapbook/Excalifont-OFL.txt
        share/licenses/scrapbook/LiberationSerif-OFL.txt
        share/licenses/scrapbook/FantasqueSansMNerdFont-OFL.txt)
    if(EXISTS "${PREFIX}/${file}")
        file(REMOVE "${PREFIX}/${file}")
        message(STATUS "Removed ${PREFIX}/${file}")
    endif()
endforeach()
file(GLOB left "${PREFIX}/share/licenses/scrapbook/*")
if(NOT left)
    file(REMOVE_RECURSE "${PREFIX}/share/licenses/scrapbook")
endif()
message(STATUS "Your journal, boards and settings were left where they are.")
