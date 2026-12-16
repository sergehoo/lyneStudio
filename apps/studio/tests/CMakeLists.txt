# Tests automatiques de Lyne Studio (Qt Test, lancés par ctest).

function(lyne_add_test name)
    cmake_parse_arguments(ARG "NATIVE_PLATFORM" "" "LIBS" ${ARGN})
    qt_add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE lyne_studio_core Qt6::Test ${ARG_LIBS})
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(${name} PRIVATE LYNE_SAMPLES_DIR="${CMAKE_SOURCE_DIR}/samples/media"
                                               LYNE_REPO_DIR="${CMAKE_SOURCE_DIR}")
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 120)
    if(NOT ARG_NATIVE_PLATFORM)
        # « offscreen » : ces tests n'ont besoin d'aucune fenêtre ni du système graphique.
        set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
endfunction()

# Garde-fous sur le code source (littéraux Latin-1 accentués).
add_test(NAME check_source COMMAND ${CMAKE_SOURCE_DIR}/tools/check-source.sh)

lyne_add_test(tst_output_routing)
lyne_add_test(tst_session)
lyne_add_test(tst_air_status)
lyne_add_test(tst_control_server)
lyne_add_test(tst_remote_http)
lyne_add_test(tst_library)
lyne_add_test(tst_remote_devices)
lyne_add_test(tst_content)
lyne_add_test(tst_bible)
lyne_add_test(tst_titles)
lyne_add_test(tst_timing)
lyne_add_test(tst_theme_layout)
lyne_add_test(tst_program_mix)
lyne_add_test(tst_scene)
lyne_add_test(tst_source_pool)
lyne_add_test(tst_source_state)
lyne_add_test(tst_broadcast_hub)
lyne_add_test(tst_broadcast_gateway)
lyne_add_test(tst_srt_receiver)
target_compile_definitions(tst_srt_receiver PRIVATE LYNE_SRT_TOOLS="${LYNE_MEDIA_DEPS}/prefix/bin")
# Ces deux essais encodent et transmettent en direct : seuls, pour que la charge des autres ne fausse pas leurs mesures.
set_tests_properties(tst_srt_receiver tst_broadcast_gateway PROPERTIES RUN_SERIAL TRUE)
lyne_add_test(tst_ticker)
lyne_add_test(tst_catalog)
lyne_add_test(tst_editor)
lyne_add_test(tst_pptx LIBS Qt6::CorePrivate)
# Teste le décodage d'une vidéo extraite : demande le système multimédia du poste.
lyne_add_test(tst_pptx_import NATIVE_PLATFORM LIBS Qt6::CorePrivate)
lyne_add_test(tst_scripture_fit)
lyne_add_test(tst_sequence)
lyne_add_test(tst_richtext)
lyne_add_test(tst_sequence_playback NATIVE_PLATFORM)
lyne_add_test(tst_show_package)
lyne_add_test(tst_ecdsa)
lyne_add_test(tst_tls_identity)
lyne_add_test(tst_canonical_json)
lyne_add_test(tst_installation_key)
lyne_add_test(tst_sync_store)
lyne_add_test(tst_cloud_sync)
lyne_add_test(tst_cloud_http)
lyne_add_test(tst_display_awake)
lyne_add_test(tst_command_help)
target_link_libraries(tst_command_help PRIVATE Qt6::QuickControls2)

# Le décodage réel passe par le backend multimédia du système (AVFoundation
# sur macOS), qui exige la plateforme graphique native et sa boucle
# d'événements : ce test ne tourne donc pas en « offscreen ». Il n'ouvre
# aucune fenêtre.
lyne_add_test(tst_media_probe NATIVE_PLATFORM)
lyne_add_test(tst_media_playback NATIVE_PLATFORM)
# Relit l'image d'une vraie fenêtre : demande le système graphique du poste.
lyne_add_test(tst_output_tap NATIVE_PLATFORM)

# QR codes : sur macOS, les codes générés sont relus par le décodeur du système.
lyne_add_test(tst_qr_code)
if(APPLE)
    target_sources(tst_qr_code PRIVATE support/QrDecode_mac.mm)
    set_source_files_properties(support/QrDecode_mac.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    target_compile_definitions(tst_qr_code PRIVATE LYNE_HAVE_SYSTEM_QR_DECODER)
    target_link_libraries(tst_qr_code PRIVATE "-framework CoreImage" "-framework CoreGraphics")
endif()

# Hôte d'essai du serveur de contrôle, utilisé par les essais de bout en bout
# de la télécommande (apps/remote/e2e). Outil de développement, non livré.
qt_add_executable(lyne-control-testhost support/control_testhost.cpp)
target_link_libraries(lyne-control-testhost PRIVATE lyne_studio_core)

# Bout en bout de la synchronisation contre la vraie API Lyne Admin : lancé par
# tools/sync-e2e.sh, qui prépare la base, le compte d'essai et le serveur. Il
# n'est pas inscrit dans ctest, qui doit rester autonome.
qt_add_executable(tst_cloud_e2e tst_cloud_e2e.cpp)
target_link_libraries(tst_cloud_e2e PRIVATE lyne_studio_core Qt6::Test)
target_include_directories(tst_cloud_e2e PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(tst_cloud_e2e PRIVATE LYNE_SAMPLES_DIR="${CMAKE_SOURCE_DIR}/samples/media")

if(TARGET lyne_sim_obs)
    lyne_add_test(tst_obs_adapter LIBS lyne_sim_obs)
endif()
