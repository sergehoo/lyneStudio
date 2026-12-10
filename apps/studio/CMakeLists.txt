# Lyne Studio — application de régie native (C++20 / Qt 6 / QML).

# --- Bibliothèque du moteur : tout sauf l'interface et le point d'entrée -------
# Les tests et les outils s'y relient directement.
set(LYNE_CORE_SOURCES
    src/core/AppInfo.h
    src/core/Journal.h
    src/core/Journal.cpp
    src/core/TextUtils.h
    src/core/TextUtils.cpp
    src/data/Model.h
    src/data/Model.cpp
    src/data/Database.h
    src/data/Database.cpp
    src/data/Library.h
    src/data/Library.cpp
    src/content/BuiltinThemes.h
    src/content/BuiltinThemes.cpp
    src/content/SongParser.h
    src/content/SongParser.cpp
    src/content/Bible.h
    src/content/Bible.cpp
    src/content/SlideBuilder.h
    src/content/SlideBuilder.cpp
    src/outputs/ScreenManager.h
    src/outputs/ScreenManager.cpp
    src/outputs/OutputRouting.h
    src/outputs/OutputRouting.cpp
    src/outputs/OutputController.h
    src/outputs/OutputController.cpp
    src/outputs/NativeWindowTools.h
    src/presentation/LiveState.h
    src/presentation/LiveState.cpp
    src/media/MediaCapabilities.h
    src/media/MediaCapabilities.cpp
    src/media/MediaProbe.h
    src/media/MediaProbe.cpp
    src/media/MediaEngine.h
    src/media/MediaEngine.cpp
    src/media/MediaLab.h
    src/media/MediaLab.cpp
    src/media/NativeMediaInspector.h
    src/control/LocalControlServer.h
    src/control/LocalControlServer.cpp
    src/hardware/DeviceAdapter.h
    src/hardware/DeviceAdapter.cpp
    src/hardware/SerialPortScanner.h
    src/hardware/SerialPortScanner.cpp
    src/hardware/encoders/ObsWebSocketAdapter.h
    src/hardware/encoders/ObsWebSocketAdapter.cpp
)

# Enveloppes natives : une implémentation macOS, une implémentation neutre ailleurs.
if(APPLE)
    set(LYNE_NATIVE_SOURCES
        src/outputs/NativeWindowTools_mac.mm
        src/media/NativeMediaInspector_mac.mm)
    set_source_files_properties(${LYNE_NATIVE_SOURCES} PROPERTIES COMPILE_FLAGS "-fobjc-arc")
else()
    set(LYNE_NATIVE_SOURCES
        src/outputs/NativeWindowTools_generic.cpp
        src/media/NativeMediaInspector_generic.cpp)
endif()
list(APPEND LYNE_CORE_SOURCES ${LYNE_NATIVE_SOURCES})

qt_add_library(lyne_studio_core STATIC ${LYNE_CORE_SOURCES})
target_include_directories(lyne_studio_core PUBLIC src)
target_compile_definitions(lyne_studio_core PUBLIC LYNE_VERSION="${PROJECT_VERSION}")
target_link_libraries(lyne_studio_core PUBLIC
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Multimedia Qt6::SerialPort Qt6::WebSockets Qt6::Network Qt6::Sql)
if(APPLE)
    target_link_libraries(lyne_studio_core PUBLIC
        "-framework AppKit" "-framework AVFoundation" "-framework CoreMedia" "-framework VideoToolbox")
endif()
if(NOT MSVC)
    target_compile_options(lyne_studio_core PRIVATE -Wall -Wextra)
endif()

# --- Application --------------------------------------------------------------
qt_add_executable(lyne-studio
    src/main.cpp
    src/selftest/SelfTest.h
    src/selftest/SelfTest.cpp
)

set(LYNE_QML_FILES
    qml/Main.qml
    qml/Theme.qml
    qml/LButton.qml
    qml/LField.qml
    qml/LComboBox.qml
    qml/Panel.qml
    qml/TestPattern.qml
    qml/SlideSurface.qml
    qml/OutputView.qml
    qml/IdentifyOverlay.qml
    qml/ScreensPanel.qml
    qml/LivePanel.qml
    qml/MediaPanel.qml
    qml/DevicesPanel.qml
    qml/ControlPanel.qml
    qml/ObsPanel.qml
    qml/JournalPanel.qml
)

# Les fichiers QML sont rangés à plat dans le module : ils voisinent ainsi avec
# le qmldir, ce qui rend le singleton Theme visible de tous.
foreach(qml_file IN LISTS LYNE_QML_FILES)
    get_filename_component(qml_name ${qml_file} NAME)
    set_source_files_properties(${qml_file} PROPERTIES QT_RESOURCE_ALIAS ${qml_name})
endforeach()
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(lyne-studio
    URI Lyne.Studio
    VERSION 1.0
    QML_FILES ${LYNE_QML_FILES}
    NO_LINT
)

target_link_libraries(lyne-studio PRIVATE lyne_studio_core Qt6::QuickControls2)

set_target_properties(lyne-studio PROPERTIES
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME "Lyne Studio"
    MACOSX_BUNDLE_GUI_IDENTIFIER "app.lynepresenter.studio"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    WIN32_EXECUTABLE TRUE
)
