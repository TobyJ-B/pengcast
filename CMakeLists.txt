cmake_minimum_required(VERSION 3.20)
project(launcher LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()
add_compile_options(-Wall -Wextra)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network Sql)
find_package(LayerShellQt REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(QALCULATE REQUIRED IMPORTED_TARGET libqalculate)

# Everything without a window, so the tests can use it
add_library(core STATIC src/apps.cpp src/search.cpp src/usage.cpp src/calc.cpp src/dictionary.cpp src/store.cpp src/wallpaper.cpp)
target_include_directories(core PUBLIC src)
target_link_libraries(core PUBLIC Qt6::Core Qt6::Gui Qt6::Sql PkgConfig::QALCULATE)

add_executable(launcher src/main.cpp src/panel.cpp src/desktop.cpp)
target_link_libraries(launcher PRIVATE core Qt6::Widgets Qt6::Network LayerShellQt::Interface)
install(TARGETS launcher RUNTIME DESTINATION bin)

enable_testing()
add_executable(tests tests/tests.cpp)
target_link_libraries(tests PRIVATE core)
add_test(NAME tests COMMAND tests)
