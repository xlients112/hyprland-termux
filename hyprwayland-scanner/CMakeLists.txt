cmake_minimum_required(VERSION 3.27)
project(hyprwayland-scanner VERSION 0.4.6 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)

add_library(pugixml STATIC pugixml.cpp)
target_include_directories(pugixml PUBLIC .)

add_executable(hyprwayland-scanner src/main.cpp)
target_compile_definitions(hyprwayland-scanner PRIVATE SCANNER_VERSION="0.4.6")
target_link_libraries(hyprwayland-scanner PRIVATE pugixml)

install(TARGETS hyprwayland-scanner RUNTIME DESTINATION bin)
