cmake_minimum_required(VERSION 3.16)
project(adoption C)

set(CMAKE_C_STANDARD 11)

add_executable(app
    src/main.c
    src/words.c
    src/lower.c
)
target_include_directories(app PRIVATE src)
