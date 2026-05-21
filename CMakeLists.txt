cmake_minimum_required(VERSION 3.20)
project(lab10 CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra)

add_library(database INTERFACE)
target_include_directories(database INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/lib)

add_executable(valkey main.cpp)
target_link_libraries(valkey PRIVATE database)

enable_testing()
add_executable(test_database tests/test.cpp)
target_link_libraries(test_database PRIVATE database)
target_compile_options(test_database PRIVATE -UNDEBUG)

foreach(name string list set geo global expire memory wrongtype pattern haversine)
  add_test(NAME ${name} COMMAND test_database ${name})
endforeach()