cmake_minimum_required(VERSION 3.12)
project(backend)

set(CMAKE_CXX_STANDARD 17)

find_package(nlohmann_json 3.2.0 REQUIRED)
find_package(CURL REQUIRED)
add_executable(backend main.cpp)
target_link_libraries(backend sqlite3 CURL::libcurl nlohmann_json::nlohmann_json)

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_executable(import_test tests/import_test.cpp)
    target_link_libraries(import_test sqlite3 CURL::libcurl nlohmann_json::nlohmann_json)
    add_test(NAME daily_import_and_repair
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_repair.py $<TARGET_FILE:import_test>)
endif()
