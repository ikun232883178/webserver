cmake_minimum_required(VERSION 3.0)
project(cdsys)

add_executable(logTest logtest.cpp ${SRC_LOG} )
target_link_libraries(logTest pthread)