cmake_minimum_required(VERSION 3.24)

project(LynePresenter
    VERSION 0.1.0
    DESCRIPTION "Lyne Presenter — régie audiovisuelle native"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(APPLE)
    enable_language(OBJCXX)
    set(CMAKE_OBJCXX_STANDARD 20)
endif()

# GuiPrivate : la relecture de l'image rendue par une sortie (OutputTap) passe par QRhi, API de Qt à
# compatibilité limitée entre versions ; le choix est fait sciemment, l'avertissement de CMake est donc tu.
set(QT_NO_PRIVATE_MODULE_WARNING ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS
    Core CorePrivate Gui GuiPrivate Qml Quick QuickControls2 Multimedia SerialPort WebSockets Network Sql Concurrent Test Xml)

qt_standard_project_setup(REQUIRES 6.8)

option(LYNE_BUILD_TESTS "Compiler les tests automatiques" ON)
option(LYNE_BUILD_SIMULATORS "Compiler les simulateurs de matériel" ON)

if(LYNE_BUILD_SIMULATORS)
    add_subdirectory(tools/simulators)
endif()

add_subdirectory(apps/studio)
add_subdirectory(apps/studio/bench)

if(LYNE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(apps/studio/tests)
endif()
