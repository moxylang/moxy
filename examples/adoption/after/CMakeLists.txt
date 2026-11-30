cmake_minimum_required(VERSION 3.16)
project(adoption C)

set(CMAKE_C_STANDARD 11)

find_program(MOXY moxy REQUIRED)

# Turn each .mxy file into C inside the build tree. -I lets the generated C
# find the C headers the .mxy file includes. DEPENDS lists the file and every
# header, so editing either regenerates the C.
function(moxy_sources out)
    set(generated)
    foreach(src IN LISTS ARGN)
        get_filename_component(name ${src} NAME_WE)
        set(c ${CMAKE_CURRENT_BINARY_DIR}/moxy/${name}.c)
        add_custom_command(
            OUTPUT ${c}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/moxy
            COMMAND ${MOXY} emit ${CMAKE_CURRENT_SOURCE_DIR}/${src} -o ${c}
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/${src} ${CMAKE_CURRENT_SOURCE_DIR}/src/text.h
            COMMENT "moxy emit ${src}"
            VERBATIM)
        list(APPEND generated ${c})
    endforeach()
    set(${out} ${generated} PARENT_SCOPE)
endfunction()

moxy_sources(MOXY_C src/words.mxy)

add_executable(app
    src/main.c
    src/lower.c
    ${MOXY_C}
)
target_include_directories(app PRIVATE src)
