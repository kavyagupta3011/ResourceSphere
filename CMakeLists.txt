cmake_minimum_required(VERSION 3.16)
project(ResourceSphere CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Threads REQUIRED)

add_executable(rsphere
    src/main.cpp
    src/core/UserManager.cpp
    src/core/ResourceManager.cpp
    src/core/RequestManager.cpp
)

target_include_directories(rsphere PRIVATE include)
target_link_libraries(rsphere PRIVATE Threads::Threads)

if(MSVC)
    target_compile_options(rsphere PRIVATE /W4)
else()
    target_compile_options(rsphere PRIVATE -Wall -Wextra)
endif()
