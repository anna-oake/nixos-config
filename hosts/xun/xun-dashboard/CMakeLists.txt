cmake_minimum_required(VERSION 3.21)
project(xun-dashboard LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
find_package(Qt6 6.11 REQUIRED COMPONENTS Quick Multimedia WebSockets)
find_package(yaml-cpp CONFIG REQUIRED)
qt_standard_project_setup(REQUIRES 6.5)
qt_add_executable(xun-dashboard main.cpp DashboardSettings.cpp)
if(APPLE)
    set_target_properties(xun-dashboard PROPERTIES MACOSX_BUNDLE FALSE)
    target_sources(xun-dashboard PRIVATE peripherals/DesktopPreview.cpp)
else()
    find_package(Qt6 REQUIRED COMPONENTS DBus)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(DEVICE REQUIRED IMPORTED_TARGET libssc libpulse-mainloop-glib gio-unix-2.0 gstreamer-app-1.0 gstreamer-video-1.0)
    target_sources(xun-dashboard PRIVATE
        scrypted/LinuxPlayback.cpp
        peripherals/XunDevices.cpp
        peripherals/audio.c
        peripherals/bluetooth.c
        peripherals/camera.c
        peripherals/cover.c
        peripherals/light.c
        peripherals/motion.c
        peripherals/system.c
        peripherals/worker.c
    )
    target_link_libraries(xun-dashboard PRIVATE Qt6::DBus PkgConfig::DEVICE)
endif()
target_include_directories(xun-dashboard PRIVATE peripherals scrypted)

set(views
    Main.qml
    cards/CameraStrip.qml
    ui/DashboardWindow.qml
    ui/Theme.qml
    ui/BugButton.qml
    ui/CameraCard.qml
    ui/Card.qml
    ui/Readout.qml
    ui/PowerMenu.qml
    ui/ControlKey.qml
    ui/Field.qml
    pages/InputPage.qml
    pages/OpticsPage.qml
    pages/AudioPage.qml
    pages/RouteCard.qml
    pages/RadioPage.qml
)
# Keep a single QML namespace while grouping source files by responsibility.
foreach(view IN LISTS views)
    get_filename_component(name "${view}" NAME)
    set_source_files_properties("${view}" PROPERTIES QT_RESOURCE_ALIAS "${name}")
endforeach()
set_source_files_properties(ui/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
qt_add_qml_module(xun-dashboard URI Xun VERSION 1.0
    OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Xun"
    SOURCES scrypted/CameraSession.cpp scrypted/CameraSession.h
            scrypted/CameraDirectory.cpp scrypted/CameraDirectory.h
            peripherals/PeripheralTests.cpp peripherals/PeripheralTests.h
            peripherals/ContactSurface.cpp peripherals/ContactSurface.h
            peripherals/MotionTrace.cpp peripherals/MotionTrace.h
    QML_FILES ${views}
)
target_link_libraries(xun-dashboard PRIVATE Qt6::Quick Qt6::Multimedia Qt6::WebSockets yaml-cpp::yaml-cpp)
target_compile_definitions(xun-dashboard PRIVATE PIPEWIRE_BIN="${PIPEWIRE_BIN}" DASHBOARD_DATA_DIR="${CMAKE_INSTALL_PREFIX}/share/xun-dashboard")
install(TARGETS xun-dashboard DESTINATION bin)
