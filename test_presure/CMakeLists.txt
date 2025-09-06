cmake_minimum_required(VERSION 3.0)

project(cdsys)

add_executable(webbench socket.cpp webbench.cpp ${SRC_LOGSYS})

target_link_libraries(webbench pthread)