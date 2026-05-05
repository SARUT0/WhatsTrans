cmake_minimum_required(VERSION 3.16)
project(WhatsTransPlus VERSION 0.1 LANGUAGES CXX)

#–– Compiler settings ––
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

#–– Qt automagic ––
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

#–– Qt6 location (Windows) ––
set(Qt6_DIR "C:/Qt/6.9.2/mingw_64/lib/cmake/Qt6")

#–– Find Qt6 modules ––
find_package(Qt6 REQUIRED COMPONENTS Widgets Core Gui Concurrent)

#–– Source files ––
set(SOURCES
    # Root
    src/main.cpp

    # GUI
    src/gui/MainWindow.cpp
    src/gui/MainWindow.ui
    src/gui/SettingsSidebar.cpp
    src/gui/IOSRestoreView.cpp
    src/gui/MediaPreviewer.cpp

    src/gui/widgets/AndroidDeviceWidget.cpp
    src/gui/widgets/Spinner.cpp
    src/gui/widgets/ToggleSwitch.cpp

    # Core
    src/core/AndroidAutoBackup.cpp
    src/core/AndroidExtractor.cpp
    src/core/ChatExporter.cpp
    src/core/ChatParser.cpp
    src/core/DeviceManager.cpp
    src/core/IOSBuilder.cpp
    src/core/TransferOrchestrator.cpp
    src/core/RestorePreviewer.cpp

    # Utils
    src/utils/FileUtils.cpp
    src/utils/JsonUtils.cpp
    src/utils/Logger.cpp
    src/utils/MinimalTarExtractor.cpp

    # Engine
    src/engine/TransferEngine.cpp

    # Third-party
    third_party/sqlite/sqlite3.c
)

#–– Main executable ––
add_executable(${PROJECT_NAME} ${SOURCES}
        src/core/TransferOrchestrator.cpp)

#–– Include paths ––
#   Quote every path so spaces don’t break them.
target_include_directories(${PROJECT_NAME}
    PRIVATE
        "${CMAKE_SOURCE_DIR}/src"
        "${CMAKE_SOURCE_DIR}/third_party/sqlite"
        "${CMAKE_SOURCE_DIR}/third_party/nlohmann"
        "D:/zlib-1.3.1/zlib-1.3.1"
)

#–– Qt resources ––
qt_add_resources(RESOURCES assets/resources.qrc)
target_sources(${PROJECT_NAME} PRIVATE ${RESOURCES})

#–– Link libraries ––
target_link_libraries(${PROJECT_NAME}
    PRIVATE
        sqlite3
        Qt6::Widgets
        Qt6::Core
        Qt6::Gui
        zlib
)

#–– Windows icon & deploy ––
if(WIN32)
    enable_language(RC)
    target_sources(${PROJECT_NAME}
        PRIVATE "${PROJECT_SOURCE_DIR}/assets/logo.rc"
    )
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND "${Qt6_DIR}/../../../bin/windeployqt.exe"
                "$<TARGET_FILE:${PROJECT_NAME}>"
    )
endif()

#–– Output directory ––
set_target_properties(${PROJECT_NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/bin"
)

#–– Asset installation ––
install(DIRECTORY assets/ DESTINATION "${PROJECT_SOURCE_DIR}/bin/assets")