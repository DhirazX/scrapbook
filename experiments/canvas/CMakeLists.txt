# Throwaway Phase 0 experiment: many strokes on one scene-graph item.
qt_add_executable(exp_canvas main.cpp shapes.cpp shapes.h canvasitem.cpp canvasitem.h)
qt_add_qml_module(exp_canvas URI ExpCanvas QML_FILES Main.qml)
target_include_directories(exp_canvas PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(exp_canvas PRIVATE scrapbook_flags Qt6::Quick)
