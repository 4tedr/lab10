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