cmake_minimum_required(VERSION 3.15)

project(serial_tool C)

add_executable(serial_tool WIN32
    src/main.c
)

target_link_libraries(serial_tool PRIVATE user32 gdi32)

if(MSVC)
    target_compile_options(serial_tool PRIVATE /W4 /utf-8)
else()
    target_compile_options(serial_tool PRIVATE -Wall -Wextra)
endif()

if(MINGW)
    target_link_options(serial_tool PRIVATE -municode)
endif()
