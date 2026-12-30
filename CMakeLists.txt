cmake_minimum_required(VERSION 3.24)
set(CMAKE_OSX_DEPLOYMENT_TARGET 13.0 CACHE STRING "The oldest macOS it runs on; Qt 6.11 needs this one")
project(scrapbook VERSION 0.1.0 LANGUAGES CXX)
if(WIN32)
    enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(SCRAPBOOK_REAL_DATA "Use ~/Scrapbook instead of ~/Scrapbook-dev" OFF)

find_package(Qt6 6.11 REQUIRED COMPONENTS Concurrent Gui Network Qml Quick QuickControls2 Test)
qt_standard_project_setup(REQUIRES 6.11)

# Shared warnings and, in debug builds, sanitizers.
add_library(scrapbook_flags INTERFACE)
target_compile_options(scrapbook_flags INTERFACE -Wall -Wextra -Wpedantic -Wshadow)
target_compile_options(scrapbook_flags INTERFACE
    $<$<CONFIG:Debug>:-fsanitize=address,undefined -fno-omit-frame-pointer>)
target_link_options(scrapbook_flags INTERFACE
    $<$<CONFIG:Debug>:-fsanitize=address,undefined>)

add_library(scrapbook_common STATIC
    src/common/fonts.cpp src/common/fonts.h
    src/common/timing.cpp src/common/timing.h
)
target_include_directories(scrapbook_common PUBLIC src)
target_link_libraries(scrapbook_common PUBLIC Qt6::Gui Qt6::Quick PRIVATE scrapbook_flags)
qt_add_resources(scrapbook_common fonts PREFIX / FILES
    assets/fonts/Excalifont-Regular.ttf
    assets/fonts/LiberationSerif-Regular.ttf assets/fonts/LiberationSerif-Bold.ttf
    assets/fonts/LiberationSerif-Italic.ttf assets/fonts/LiberationSerif-BoldItalic.ttf
    assets/fonts/FantasqueSansMNerdFont-Regular.ttf assets/fonts/FantasqueSansMNerdFont-Bold.ttf
    assets/fonts/FantasqueSansMNerdFont-Italic.ttf assets/fonts/FantasqueSansMNerdFont-BoldItalic.ttf)

# What each system does its own way is in files that end in its name; Linux and macOS share theirs.
set(SCRAPBOOK_SYSTEM unix)
if(WIN32)
    set(SCRAPBOOK_SYSTEM windows)
endif()

# Logic without any QML, so it can be tested without a window.
add_library(scrapbook_core STATIC
    src/common/paths.cpp src/common/paths.h
    src/common/safefile.cpp src/common/safefile.h
    src/common/platform.h src/common/platform_${SCRAPBOOK_SYSTEM}.cpp
    src/common/foldercopy.h src/common/foldercopy_${SCRAPBOOK_SYSTEM}.cpp
    src/common/settings.cpp src/common/settings.h
    src/common/config.cpp src/common/config.h
    src/common/stop.h
    src/journal/journalstore.cpp src/journal/journalstore.h
    src/journal/journalsearch.cpp src/journal/journalsearch.h
    src/journal/listediting.cpp src/journal/listediting.h
    src/journal/linktext.cpp src/journal/linktext.h
    src/journal/markdownhighlighter.cpp src/journal/markdownhighlighter.h
    src/app/singleinstance.cpp src/app/singleinstance.h
    src/app/instancelock.h src/app/instancelock_${SCRAPBOOK_SYSTEM}.cpp
    src/board/element.cpp src/board/element.h
    src/board/boarddocument.cpp src/board/boarddocument.h
    src/board/boardstore.cpp src/board/boardstore.h
    src/board/shapes.cpp src/board/shapes.h
    src/board/picturestore.cpp src/board/picturestore.h
    src/board/picturecache.cpp src/board/picturecache.h
    src/board/pagetitle.cpp src/board/pagetitle.h
    src/board/pagelinks.cpp src/board/pagelinks.h
    src/board/pagesearch.cpp src/board/pagesearch.h
    src/board/boardtext.h
    src/files/textfile.cpp src/files/textfile.h
    src/export/drawing.cpp src/export/drawing.h
    src/export/writing.cpp src/export/writing.h
    src/export/exportfile.cpp src/export/exportfile.h
)
target_include_directories(scrapbook_core PUBLIC src)
target_include_directories(scrapbook_core SYSTEM PRIVATE src/third_party/toml++) # its warnings are not ours
qt_add_resources(scrapbook_core config PREFIX / FILES assets/config/config.toml)
target_compile_definitions(scrapbook_core PRIVATE
    $<$<BOOL:${SCRAPBOOK_REAL_DATA}>:SCRAPBOOK_REAL_DATA>)
target_link_libraries(scrapbook_core PUBLIC Qt6::Gui Qt6::Network Qt6::Quick PRIVATE scrapbook_flags)

qt_add_executable(scrapbook src/main.cpp src/app/devshot.cpp src/app/devshot.h src/app/paperimage.cpp src/app/paperimage.h)
if(WIN32)
    set_target_properties(scrapbook PROPERTIES WIN32_EXECUTABLE TRUE) # no console window behind it
    target_sources(scrapbook PRIVATE packaging/windows/scrapbook.rc) # its icon and version
elseif(APPLE)
    configure_file(packaging/macos/Info.plist.in Info.plist @ONLY)
    set_source_files_properties(packaging/macos/scrapbook.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    target_sources(scrapbook PRIVATE packaging/macos/scrapbook.icns)
    set_target_properties(scrapbook PROPERTIES MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_BINARY_DIR}/Info.plist)
endif()
qt_add_resources(scrapbook paper PREFIX / FILES assets/paper/grain.png)
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
if(APPLE)
    set(SCRAPBOOK_MAC_QML qml/mac/MacMenu.qml)
endif()
qt_add_qml_module(scrapbook
    URI Scrapbook
    QML_FILES
        qml/Main.qml qml/Theme.qml qml/JournalView.qml qml/PageView.qml qml/WritingArea.qml qml/NoteLinks.qml qml/LinkFollower.qml qml/LinkPicker.qml qml/Hint.qml qml/PopIn.qml
        qml/CalendarView.qml qml/Logo.qml qml/BoardCanvasView.qml qml/BoardTools.qml qml/Sidebar.qml qml/SearchPanel.qml qml/TextButton.qml qml/InkText.qml
        qml/SketchIcon.qml qml/IconButton.qml qml/Paper.qml qml/PaperDrawn.qml qml/PaperFibres.qml qml/JournalTitle.qml qml/SettingsView.qml qml/ShortcutsPanel.qml qml/SidesSwitch.qml qml/ExportPanel.qml qml/FileView.qml
        ${SCRAPBOOK_MAC_QML}
    SOURCES
        src/journal/journalcontroller.cpp src/journal/journalcontroller.h
        src/journal/markdowneditor.cpp src/journal/markdowneditor.h
        src/journal/taskboxes.cpp src/journal/taskboxes.h
        src/files/filecontroller.cpp src/files/filecontroller.h
        src/app/pagelist.cpp src/app/pagelist.h
        src/app/searchmodel.cpp src/app/searchmodel.h
        src/app/smoothscroll.cpp src/app/smoothscroll.h
        src/app/exporter.cpp src/app/exporter.h
        src/app/qmltypes.h src/app/shortcuts.h
        src/board/boardlibrary.cpp src/board/boardlibrary.h src/board/librarylinks.cpp
        src/board/boardcanvas.cpp src/board/boardcanvas.h src/board/boardpictures.cpp
)
target_link_libraries(scrapbook PRIVATE
    scrapbook_common scrapbook_core scrapbook_flags
    Qt6::Concurrent Qt6::Quick Qt6::QuickControls2)
target_include_directories(scrapbook PRIVATE src/journal src/app src/board src/files)

enable_testing()
set(SCRAPBOOK_TEST_ENV "QT_QPA_PLATFORM=offscreen;ASAN_OPTIONS=detect_leaks=0")
if(APPLE)
    list(APPEND SCRAPBOOK_TEST_ENV "QT_QUICK_BACKEND=software") # Metal needs a real screen
endif()
foreach(name journalstore journalsearch editing singleinstance settings journalcontroller board picturestore boardlibrary boardcanvas picturecache fonts smoothscroll export files)
    qt_add_executable(test_${name} tests/test_${name}.cpp)
    target_link_libraries(test_${name} PRIVATE scrapbook_core scrapbook_flags Qt6::Test)
    add_test(NAME ${name} COMMAND test_${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 60 
        ENVIRONMENT "${SCRAPBOOK_TEST_ENV}")
endforeach()
target_sources(test_journalcontroller PRIVATE
    src/journal/journalcontroller.cpp src/journal/journalcontroller.h
    src/journal/markdowneditor.cpp src/journal/markdowneditor.h)
target_link_libraries(test_journalcontroller PRIVATE Qt6::Concurrent Qt6::Quick)
target_sources(test_boardlibrary PRIVATE
    src/board/boardlibrary.cpp src/board/boardlibrary.h src/board/librarylinks.cpp
    src/app/pagelist.cpp src/app/pagelist.h
    src/journal/markdowneditor.cpp src/journal/markdowneditor.h)
target_link_libraries(test_boardlibrary PRIVATE Qt6::Concurrent Qt6::Quick)
target_sources(test_boardcanvas PRIVATE
    src/board/boardcanvas.cpp src/board/boardcanvas.h src/board/boardpictures.cpp)
target_link_libraries(test_boardcanvas PRIVATE Qt6::Concurrent Qt6::Quick)
target_sources(test_files PRIVATE
    src/files/filecontroller.cpp src/files/filecontroller.h
    src/journal/markdowneditor.cpp src/journal/markdowneditor.h)
target_link_libraries(test_files PRIVATE Qt6::Concurrent Qt6::Quick)
target_link_libraries(test_fonts PRIVATE scrapbook_common)
target_sources(test_smoothscroll PRIVATE src/app/smoothscroll.cpp src/app/smoothscroll.h)
target_link_libraries(test_smoothscroll PRIVATE Qt6::Quick)

# Presses real keys in the whole app. Dev builds only, since it needs the dev hook.
if(NOT SCRAPBOOK_REAL_DATA)
    add_test(NAME app COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_app.sh $<TARGET_FILE:scrapbook>)
    set_tests_properties(app PROPERTIES TIMEOUT 600
        ENVIRONMENT "${SCRAPBOOK_TEST_ENV}")
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_FOUND AND NOT APPLE AND NOT WIN32)
        add_test(NAME wayland_drag COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/wayland_drag.py $<TARGET_FILE:scrapbook>)
        set_tests_properties(wayland_drag PROPERTIES TIMEOUT 90 RUN_SERIAL TRUE SKIP_RETURN_CODE 77 ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0")
    endif()
endif()

include(packaging/install.cmake)
