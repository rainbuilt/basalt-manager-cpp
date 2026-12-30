cmake_minimum_required(VERSION 3.22)
project(basalt-manager VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network Svg)

set(CORE_SOURCES
    src/core/XdgPaths.h
    src/core/XdgPaths.cpp
    src/core/I18n.h
    src/core/I18n.cpp
    src/core/AppConfig.h
    src/core/AppConfig.cpp
    src/core/BasaltConfig.h
    src/core/BasaltConfig.cpp
    src/core/HardwareInfo.h
    src/core/HardwareInfo.cpp
    src/core/BasaltPack.h
    src/core/BasaltPack.cpp
    src/core/SystemdUser.h
    src/core/SystemdUser.cpp
    src/core/BasaltApiClient.h
    src/core/BasaltApiClient.cpp
    src/core/EngineInstaller.h
    src/core/EngineInstaller.cpp
    src/core/HfModelManager.h
    src/core/HfModelManager.cpp
    src/core/Diagnostics.h
    src/core/Diagnostics.cpp
    src/core/BenchRunner.h
    src/core/BenchRunner.cpp
)

set(UI_SOURCES
    src/ui/TrayIconRenderer.h
    src/ui/TrayIconRenderer.cpp
    src/ui/DashboardTab.h
    src/ui/DashboardTab.cpp
    src/ui/ModelsTab.h
    src/ui/ModelsTab.cpp
    src/ui/ConfigTab.h
    src/ui/ConfigTab.cpp
    src/ui/LogsTab.h
    src/ui/LogsTab.cpp
    src/ui/EngineTab.h
    src/ui/EngineTab.cpp
    src/ui/BenchTab.h
    src/ui/BenchTab.cpp
    src/ui/SettingsTab.h
    src/ui/SettingsTab.cpp
    src/ui/FirstRunWizard.h
    src/ui/FirstRunWizard.cpp
    src/ui/MainWindow.h
    src/ui/MainWindow.cpp
    src/ui/TrayController.h
    src/ui/TrayController.cpp
)

qt_add_executable(basalt-manager
    src/main.cpp
    ${CORE_SOURCES}
    ${UI_SOURCES}
    resources/resources.qrc
)

target_include_directories(basalt-manager PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_definitions(basalt-manager PRIVATE
    BASALT_MANAGER_VERSION="${PROJECT_VERSION}"
)

target_compile_options(basalt-manager PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Wno-unused-parameter
)

target_link_libraries(basalt-manager PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    Qt6::Svg
)

install(TARGETS basalt-manager RUNTIME DESTINATION bin)
install(DIRECTORY locales DESTINATION share/basalt-manager)
install(FILES pics/app-icon.svg DESTINATION share/icons/hicolor/scalable/apps RENAME basalt-manager.svg)
