# Lyne Studio — application de régie native (C++20 / Qt 6 / QML).

# --- Bibliothèque du moteur : tout sauf l'interface et le point d'entrée -------
# Les tests et les outils s'y relient directement.
set(LYNE_CORE_SOURCES
    src/core/AppInfo.h
    src/core/Journal.h
    src/core/Journal.cpp
    src/core/TextUtils.h
    src/core/TextUtils.cpp
    src/core/VariantListModel.h
    src/core/VariantListModel.cpp
    src/core/SystemMonitor.h
    src/core/SystemMonitor.cpp
    src/core/ShortcutSettings.h
    src/core/ShortcutSettings.cpp
    src/core/ZipStore.h
    src/core/ZipStore.cpp
    src/core/QrCode.h
    src/core/QrCode.cpp
    src/core/EcdsaP256.h
    src/core/EcdsaP256.cpp
    src/core/CanonicalJson.h
    src/core/CanonicalJson.cpp
    src/core/PowerAssertion.h
    src/core/DisplayAwake.h
    src/core/DisplayAwake.cpp
    src/cloud/InstallationKey.h
    src/cloud/InstallationKey.cpp
    src/cloud/CloudBackend.h
    src/cloud/HttpCloudBackend.h
    src/cloud/HttpCloudBackend.cpp
    src/cloud/CloudSync.h
    src/cloud/CloudSync.cpp
    src/data/ShowPackage.h
    src/data/ShowPackage.cpp
    src/data/RemoteDevices.h
    src/data/RemoteDevices.cpp
    src/data/SyncStore.h
    src/data/SyncStore.cpp
    src/app/StudioController.h
    src/app/StudioController.cpp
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
    src/content/TitleTemplates.h
    src/content/TitleTemplates.cpp
    src/content/BibleSearch.h
    src/content/BibleSearch.cpp
    src/content/SlideBuilder.h
    src/content/SlideBuilder.cpp
    src/content/Sequence.cpp
    src/content/RichText.cpp
    src/content/RichText.h
    src/content/Sequence.h
    src/outputs/ScreenManager.h
    src/outputs/ScreenManager.cpp
    src/outputs/OutputRouting.h
    src/outputs/OutputRouting.cpp
    src/outputs/OutputController.h
    src/outputs/OutputController.cpp
    src/outputs/OutputTap.h
    src/outputs/OutputTap.cpp
    src/outputs/OutputMirror.h
    src/outputs/OutputMirror.cpp
    src/outputs/NativeWindowTools.h
    src/outputs/StageDisplay.h
    src/outputs/StageDisplay.cpp
    src/outputs/ScreenConfig.h
    src/outputs/ScreenConfig.cpp
    src/presentation/MotionGuard.h
    src/presentation/MotionGuard.cpp
    src/presentation/SlideResolver.h
    src/presentation/TextFit.h
    src/presentation/SlideResolver.cpp
    src/presentation/TextFit.cpp
    src/presentation/SequencePlayer.cpp
    src/presentation/SequencePlayer.h
    src/presentation/ServiceDocument.h
    src/presentation/ServiceDocument.cpp
    src/presentation/LiveSession.h
    src/presentation/LiveSession.cpp
    src/media/MediaCapabilities.h
    src/media/MediaCapabilities.cpp
    src/media/MediaProbe.h
    src/media/SourcePool.h
    src/media/SourceState.h
    src/media/FrameQueue.h
    src/media/SrtReceiver.h
    src/media/MediaProbe.cpp
    src/media/SourcePool.cpp
    src/media/SourceState.cpp
    src/media/FrameQueue.cpp
    src/media/SrtReceiver.cpp
    src/media/MediaEngine.h
    src/media/MediaEngine.cpp
    src/media/MediaLab.h
    src/media/MediaLab.cpp
    src/media/MediaImporter.h
    src/media/MediaImporter.cpp
    src/media/NativeMediaInspector.h
    src/media/NativeAudioPeaks.h
    src/media/MediaPoster.h
    src/media/MediaPoster.cpp
    src/media/MediaWaveform.cpp
    src/media/BackgroundTemplates.cpp
    src/outputs/FrameClock.cpp
    src/presentation/ProgramMix.cpp
    src/presentation/Scene.cpp
    src/presentation/Ticker.cpp
    src/core/SceneClock.cpp
    src/core/SceneClock.h
    src/presentation/Ticker.h
    src/presentation/ProgramMix.h
    src/presentation/Scene.h
    src/outputs/FrameClock.h
    src/core/MainThreadWatchdog.cpp
    src/core/MainThreadWatchdog.h
    src/media/BackgroundTemplates.h
    src/media/MediaWaveform.h
    src/app/BibleDesk.h
    src/app/BibleDesk.cpp
    src/app/ContentCatalog.h
    src/app/ContentCatalog.cpp
    src/app/AirStatus.h
    src/app/AirStatus.cpp
    src/content/PptxReader.h
    src/content/PptxReader.cpp
    src/content/PdfPages.h
    src/content/OfficeRenderer.cpp
    src/app/PresentationImporter.h
    src/app/PresentationImporter.cpp
    src/app/KeyboardHome.cpp
    src/app/RichTextTools.cpp
    src/app/RichTextTools.h
    src/app/KeyboardHome.h
    src/app/CommandHelp.h
    src/app/CommandHelp.cpp
    src/control/LocalControlServer.h
    src/control/BroadcastHub.h
    src/control/BroadcastGateway.h
    src/control/LocalControlServer.cpp
    src/control/BroadcastHub.cpp
    src/control/BroadcastGateway.cpp
    src/control/RemoteHttpServer.h
    src/control/RemoteHttpServer.cpp
    src/control/TlsIdentity.h
    src/control/TlsIdentity.cpp
    src/control/QrImageProvider.h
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
        src/media/NativeMediaInspector_mac.mm
        src/media/NativeAudioPeaks_mac.mm
        src/core/EcdsaP256_mac.mm
        src/cloud/InstallationKey_mac.mm
        src/core/PowerAssertion_mac.mm
        src/content/PdfPages_mac.mm)
    set_source_files_properties(${LYNE_NATIVE_SOURCES} PROPERTIES COMPILE_FLAGS "-fobjc-arc")
else()
    set(LYNE_NATIVE_SOURCES
        src/outputs/NativeWindowTools_generic.cpp
        src/media/NativeMediaInspector_generic.cpp
        src/media/NativeAudioPeaks_generic.cpp
        src/core/EcdsaP256_generic.cpp
        src/cloud/InstallationKey_generic.cpp
        src/core/PowerAssertion_generic.cpp
        src/content/PdfPages_generic.cpp)
endif()
list(APPEND LYNE_CORE_SOURCES ${LYNE_NATIVE_SOURCES})

qt_add_library(lyne_studio_core STATIC ${LYNE_CORE_SOURCES})
target_include_directories(lyne_studio_core PUBLIC src)
target_compile_definitions(lyne_studio_core PUBLIC LYNE_VERSION="${PROJECT_VERSION}")

# --- Réception réseau (téléphone en SRT) --------------------------------------------------------------------
# FFmpeg en version LGPL et libsrt, construits hors du dépôt par tools/build-media-deps.sh (décision 0002). Sans eux,
# Lyne se construit quand même : la réception SRT est alors refusée, avec la raison.
set(LYNE_MEDIA_DEPS "$ENV{HOME}/Library/Caches/LyneStudio/media-deps" CACHE PATH "Bibliothèques de réception réseau")
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND AND EXISTS "${LYNE_MEDIA_DEPS}/prefix/lib/pkgconfig/libavformat.pc")
    set(ENV{PKG_CONFIG_PATH} "${LYNE_MEDIA_DEPS}/prefix/lib/pkgconfig:$ENV{PKG_CONFIG_PATH}")
    pkg_check_modules(LYNE_FFMPEG IMPORTED_TARGET libavformat libavcodec libavutil)
endif()
if(LYNE_FFMPEG_FOUND)
    target_link_libraries(lyne_studio_core PUBLIC PkgConfig::LYNE_FFMPEG)
    target_compile_definitions(lyne_studio_core PUBLIC LYNE_HAS_FFMPEG=1)
    message(STATUS "Réception SRT : FFmpeg ${LYNE_FFMPEG_libavformat_VERSION} (LGPL) de ${LYNE_MEDIA_DEPS}")
else()
    message(STATUS "Réception SRT absente : lancer tools/build-media-deps.sh")
endif()
target_link_libraries(lyne_studio_core PUBLIC
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Multimedia Qt6::SerialPort Qt6::WebSockets Qt6::Network Qt6::Sql Qt6::Concurrent
    # Relecture de l'image rendue par une sortie (QRhi : API de Qt Gui à compatibilité limitée, voir OutputTap).
    Qt6::GuiPrivate
    # Lecture des présentations PowerPoint : paquet ZIP (QZipReader, privé à Qt Core) et XML.
    Qt6::CorePrivate Qt6::Xml)
if(APPLE)
    target_link_libraries(lyne_studio_core PUBLIC
        "-framework AppKit" "-framework AVFoundation" "-framework CoreMedia" "-framework VideoToolbox"
        "-framework Security" "-framework IOKit" "-framework ApplicationServices")
endif()
if(NOT MSVC)
    target_compile_options(lyne_studio_core PRIVATE -Wall -Wextra)
endif()

# --- Application --------------------------------------------------------------
qt_add_executable(lyne-studio
    src/main.cpp
    src/selftest/SelfTest.h
    src/selftest/SelfTest.cpp
    src/selftest/SelfTestInterface.cpp
)

set(LYNE_QML_FILES
    qml/AvDialog.qml
    qml/BiblePanel.qml
    qml/BoundArea.qml
    qml/BoundField.qml
    qml/CloudPanel.qml
    qml/CollapsedRail.qml
    qml/CommandBar.qml
    qml/ConfirmDialog.qml
    qml/ControlPanel.qml
    qml/DevicesPanel.qml
    qml/IdentifyOverlay.qml
    qml/InspectorPanel.qml
    qml/JournalPanel.qml
    qml/LButton.qml
    qml/LCheck.qml
    qml/LComboBox.qml
    qml/LDialog.qml
    qml/LField.qml
    qml/LTextArea.qml
    qml/LibBible.qml
    qml/LibContent.qml
    qml/LibDevices.qml
    qml/LibMedia.qml
    qml/BackgroundGallery.qml
    qml/TickerLayer.qml
    qml/TickerEditor.qml
    qml/LibPlaylists.qml
    qml/LibQuick.qml
    qml/LibServices.qml
    qml/LibSongs.qml
    qml/LibThemes.qml
    qml/LibTitles.qml
    qml/LibraryPanel.qml
    qml/LibraryRow.qml
    qml/Main.qml
    qml/ObsPanel.qml
    qml/OutputView.qml
    qml/Panel.qml
    qml/PreviewPanel.qml
    qml/PromptDialog.qml
    qml/RegieView.qml
    qml/FullText.qml
    qml/MediaFrame.qml
    qml/MediaFraming.qml
    qml/PresentationImportDialog.qml
    qml/PipLayer.qml
    qml/ProgramBadge.qml
    qml/RegiePanel.qml
    qml/RundownPanel.qml
    qml/SceneEditor.qml
    qml/ScreenConfigDialog.qml
    qml/ShortcutsDialog.qml
    qml/SlideLayer.qml
    qml/SequenceLayer.qml
    qml/SequenceEditor.qml
    qml/ClipInspector.qml
    qml/ValueControl.qml
    qml/ColorPicker.qml
    qml/RichTextEditor.qml
    qml/SlideView.qml
    qml/SlidesPanel.qml
    qml/StateChip.qml
    qml/SongDialog.qml
    qml/StageView.qml
    qml/TestPattern.qml
    qml/TestView.qml
    qml/Theme.qml
    qml/TopBar.qml
    qml/WorkspaceSwitch.qml
)

# Les fichiers QML sont rangés à plat dans le module : ils voisinent ainsi avec
# le qmldir, ce qui rend le singleton Theme visible de tous.
foreach(qml_file IN LISTS LYNE_QML_FILES)
    get_filename_component(qml_name ${qml_file} NAME)
    set_source_files_properties(${qml_file} PROPERTIES QT_RESOURCE_ALIAS ${qml_name})
endforeach()
set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
set_source_files_properties(qml/RegieView.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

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
    # Modèle de CMake, plus la raison donnée à macOS pour l'accès aux caméras.
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/macos/Info.plist.in"
    WIN32_EXECUTABLE TRUE
)

# --- Télécommande Lyne Remote ------------------------------------------------------
# La PWA compilée (pnpm build dans apps/remote) est recopiée à côté de
# l'application à chaque compilation ; son absence n'empêche pas de compiler.
if(APPLE)
    set(LYNE_REMOTE_DESTINATION "$<TARGET_FILE_DIR:lyne-studio>/../Resources/remote")
else()
    set(LYNE_REMOTE_DESTINATION "$<TARGET_FILE_DIR:lyne-studio>/remote")
endif()
add_custom_target(lyne-remote-files ALL
    COMMAND ${CMAKE_COMMAND}
        -D "SRC=${CMAKE_SOURCE_DIR}/apps/remote/dist"
        -D "DST=${LYNE_REMOTE_DESTINATION}"
        -P "${CMAKE_SOURCE_DIR}/tools/cmake/copy-remote.cmake"
    COMMENT "Lyne Remote : copie de la PWA compilée dans l'application"
    VERBATIM
)
add_dependencies(lyne-remote-files lyne-studio)
