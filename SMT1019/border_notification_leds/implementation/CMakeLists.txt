cmake_minimum_required(VERSION 3.22)
project(wallpanel_ledd LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(WALLPANEL_LEDD_BUILD_TESTS "Build host-side daemon tests" ON)

add_library(wallpanel_led_core
    src/authorization.cpp
    src/controller.cpp
    src/protocol.cpp)
target_include_directories(wallpanel_led_core PUBLIC include)
target_compile_options(wallpanel_led_core PRIVATE -Wall -Wextra -Werror)

add_library(wallpanel_led_device src/led_device.cpp)
target_include_directories(wallpanel_led_device PUBLIC include)
target_compile_options(wallpanel_led_device PRIVATE -Wall -Wextra -Werror)

add_executable(wallpanel-ledd src/daemon_main.cpp)
target_link_libraries(wallpanel-ledd PRIVATE wallpanel_led_core wallpanel_led_device)
target_compile_options(wallpanel-ledd PRIVATE -Wall -Wextra -Werror)

add_executable(wallpanel-ledctl src/ledctl_main.cpp)
target_link_libraries(wallpanel-ledctl PRIVATE wallpanel_led_device)
target_compile_options(wallpanel-ledctl PRIVATE -Wall -Wextra -Werror)

if(ANDROID)
    find_library(LOG_LIBRARY log REQUIRED)
    target_link_libraries(wallpanel-ledd PRIVATE ${LOG_LIBRARY})
endif()

if(WALLPANEL_LEDD_BUILD_TESTS AND NOT ANDROID)
    enable_testing()
    add_executable(wallpanel-ledd-tests tests/daemon_tests.cpp)
    target_link_libraries(wallpanel-ledd-tests PRIVATE wallpanel_led_core)
    target_compile_options(wallpanel-ledd-tests PRIVATE -Wall -Wextra -Werror)
    add_test(NAME wallpanel-ledd-tests COMMAND wallpanel-ledd-tests)
endif()
