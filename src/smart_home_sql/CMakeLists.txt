cmake_minimum_required(VERSION 3.16)

project(smart_home_sql LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Core Mqtt)

qt_standard_project_setup()

qt_add_executable(smart_home_sql
  main.cpp
  SmartHomeMqttClient.cpp
)

install(TARGETS smart_home_sql
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

target_link_libraries(smart_home_sql PRIVATE Qt6::Mqtt)