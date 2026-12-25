cmake_minimum_required(VERSION 3.16)
project(MarkWrite LANGUAGES CXX VERSION 0.4.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets PrintSupport WebEngineWidgets WebChannel Network Concurrent)

add_executable(MarkWrite
    src/main.cpp
    src/MainWindow.cpp
    src/DocumentTab.cpp
    src/MarkdownEditor.cpp
    src/MarkdownHighlighter.cpp
    src/MarkdownRenderer.cpp
    src/MermaidRenderer.cpp
    src/ImageLayout.cpp
    src/ImageReferences.cpp
    src/ImageUploader.cpp
    src/RemoteImages.cpp
    src/HistoryManager.cpp
    src/HistoryDelta.cpp
    src/HistoryStore.cpp
    src/CloudSync.cpp
    src/HistoryDialog.cpp
    src/PreviewView.cpp
    src/FindBar.cpp
    src/FileIndex.cpp
    src/QuickOpenDialog.cpp
    src/FolderSearchDialog.cpp
    src/Theme.cpp
    src/PreferencesPage.cpp
    src/VditorView.cpp
    src/MdniceFormatter.cpp
    src/PublishDialog.cpp
    src/RichClipboard.cpp
    src/WeChatPublishWindow.cpp
)

# Vditor 的离线资源全部编进 qrc，避免运行时依赖 unpkg/CDN。
# qrc 前缀 /vditor 对应 resources/vditor，Vditor 的 cdn 也指向 qrc:/vditor。
set(VDITOR_RESOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/resources/vditor")
file(GLOB_RECURSE VDITOR_RESOURCE_FILES
    "${VDITOR_RESOURCE_ROOT}/*"
)
qt_add_resources(MarkWrite "vditor_assets"
    PREFIX "/vditor"
    BASE "${VDITOR_RESOURCE_ROOT}"
    FILES ${VDITOR_RESOURCE_FILES}
)

target_link_libraries(MarkWrite PRIVATE
    Qt6::Widgets
    Qt6::PrintSupport
    Qt6::WebEngineWidgets
    Qt6::WebChannel
    Qt6::Network
    Qt6::Concurrent
)

if (WIN32)
    enable_language(RC)
    set_target_properties(MarkWrite PROPERTIES WIN32_EXECUTABLE TRUE)
    target_link_libraries(MarkWrite PRIVATE Crypt32)
    target_sources(MarkWrite PRIVATE app.rc)
    set_property(SOURCE app.rc APPEND PROPERTY OBJECT_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/markwrite.ico")
endif()

qt_add_resources(MarkWrite "app_icon"
    PREFIX "/icons"
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons"
    FILES "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/markwrite-256.png"
)

if (APPLE)
    set(MACOSX_ICON "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/markwrite.icns")
    set_source_files_properties("${MACOSX_ICON}" PROPERTIES
        MACOSX_PACKAGE_LOCATION "Resources"
    )
    target_sources(MarkWrite PRIVATE "${MACOSX_ICON}")
    set_target_properties(MarkWrite PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_BUNDLE_NAME "MarkWrite"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.daitcl.markwrite"
        MACOSX_BUNDLE_COPYRIGHT "Copyright (c) 2026 daitcl"
        MACOSX_BUNDLE_ICON_FILE "markwrite.icns"
    )
endif()

install(TARGETS MarkWrite
    RUNTIME DESTINATION bin
    BUNDLE DESTINATION .
    LIBRARY DESTINATION lib
)
