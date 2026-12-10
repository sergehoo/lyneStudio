# Tests automatiques de Lyne Studio (Qt Test, lancés par ctest).

function(lyne_add_test name)
    cmake_parse_arguments(ARG "NATIVE_PLATFORM" "" "LIBS" ${ARGN})
    qt_add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE lyne_studio_core Qt6::Test ${ARG_LIBS})
    target_compile_definitions(${name} PRIVATE LYNE_SAMPLES_DIR="${CMAKE_SOURCE_DIR}/samples/media")
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES TIMEOUT 120)
    if(NOT ARG_NATIVE_PLATFORM)
        # « offscreen » : ces tests n'ont besoin d'aucune fenêtre ni du système graphique.
        set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
endfunction()

lyne_add_test(tst_output_routing)
lyne_add_test(tst_session)
lyne_add_test(tst_control_server)
lyne_add_test(tst_library)
lyne_add_test(tst_content)
lyne_add_test(tst_show_package)

# Le décodage réel passe par le backend multimédia du système (AVFoundation
# sur macOS), qui exige la plateforme graphique native et sa boucle
# d'événements : ce test ne tourne donc pas en « offscreen ». Il n'ouvre
# aucune fenêtre.
lyne_add_test(tst_media_probe NATIVE_PLATFORM)

if(TARGET lyne_sim_obs)
    lyne_add_test(tst_obs_adapter LIBS lyne_sim_obs)
endif()
