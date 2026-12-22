cmake_minimum_required(VERSION 3.24)
project(scrapbook VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(SCRAPBOOK_EXPERIMENTS "Build the throwaway Phase 0 experiments" ON)

find_package(Qt6 6.11 REQUIRED COMPONENTS Gui Qml Quick QuickControls2)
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

qt_add_executable(scrapbook src/main.cpp)
qt_add_resources(scrapbook fonts PREFIX / FILES assets/fonts/Excalifont-Regular.ttf)
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(scrapbook
    URI Scrapbook
    QML_FILES qml/Main.qml qml/Theme.qml qml/JournalView.qml qml/BoardView.qml
)
target_link_libraries(scrapbook PRIVATE
    scrapbook_common scrapbook_flags Qt6::Quick Qt6::QuickControls2)

if(SCRAPBOOK_EXPERIMENTS)
    foreach(exp editor canvas)
        if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/experiments/${exp}/CMakeLists.txt)
            add_subdirectory(experiments/${exp})
        endif()
    endforeach()
endif()
