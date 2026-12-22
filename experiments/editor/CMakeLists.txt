qt_add_executable(exp_editor main.cpp markdownhighlighter.cpp markdownhighlighter.h)
qt_add_resources(exp_editor editor_fonts
    PREFIX / BASE ${PROJECT_SOURCE_DIR}
    FILES ${PROJECT_SOURCE_DIR}/assets/fonts/Excalifont-Regular.ttf)
qt_add_qml_module(exp_editor
    URI EditorExperiment
    QML_FILES EditorMain.qml
    RESOURCES sample.md
)
target_link_libraries(exp_editor PRIVATE
    scrapbook_common scrapbook_flags Qt6::Quick Qt6::QuickControls2)
