cmake_minimum_required(VERSION 3.0)
project(cdsys)

add_executable(Server ${SRC_LOGSYS} ${SRC_MYSQL} ${SRC_HTTP} ${SRC_LOG} ${SRC_THREADPOOL} ${SRC_TIMER} ${SRC_WEBSERVER} )

target_link_libraries(Server pthread mysqlclient)