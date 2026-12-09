# Simulateurs de matériel : pour développer et tester sans équipement.
# Un essai réussi contre un simulateur ne certifie aucune compatibilité.

# --- OBS (obs-websocket 5) ---------------------------------------------------
qt_add_library(lyne_sim_obs STATIC
    obs-sim/ObsSimulator.h
    obs-sim/ObsSimulator.cpp
)
target_include_directories(lyne_sim_obs PUBLIC obs-sim)
target_link_libraries(lyne_sim_obs PUBLIC Qt6::Core Qt6::Network Qt6::WebSockets)

qt_add_executable(lyne-obs-sim obs-sim/main.cpp)
target_link_libraries(lyne-obs-sim PRIVATE lyne_sim_obs)

# --- Écran virtuel (macOS uniquement, interface système non documentée) -------
if(APPLE)
    add_executable(lyne-virtual-display virtual-display/main.mm)
    set_source_files_properties(virtual-display/main.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    target_link_libraries(lyne-virtual-display PRIVATE "-framework Cocoa" "-framework CoreGraphics")
endif()
