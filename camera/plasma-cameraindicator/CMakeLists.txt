cmake_minimum_required(VERSION 3.16)
project(acer-camera-indicator LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

find_package(ECM REQUIRED NO_MODULE)
set(CMAKE_MODULE_PATH ${ECM_MODULE_PATH})

find_package(Qt6 REQUIRED COMPONENTS Qml Quick)
find_package(KF6 REQUIRED COMPONENTS CoreAddons)
find_package(Plasma REQUIRED)

include(ECMQmlModule)

plasma_add_applet(org.kde.plasma.cameraindicator
    QML_SOURCES
        qml/main.qml
        qml/FullRepresentation.qml
    GENERATE_APPLET_CLASS
)
