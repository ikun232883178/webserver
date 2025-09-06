cmake_minimum_required(VERSION 3.0)
project(cdsys)

# 设置C++标准版本，这里设置为C++20
set(CMAKE_CXX_STANDARD 20)

# 要求使用指定的C++标准，禁止编译器使用高于指定标准的扩展
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 禁止使用编译器的C++扩展，确保代码具有更好的可移植性
set(CMAKE_CXX_EXTENSIONS OFF)
set(EXECUTABLE_OUTPUT_PATH ${PROJECT_SOURCE_DIR}/bin)


include_directories(./CGImysql/include)
include_directories(./http/include)
include_directories(./lock/include)
include_directories(./log/include)
include_directories(./threadpool/include)
include_directories(./timer/include)
include_directories(./webserver/include)
include_directories(./logsys/include)


aux_source_directory(${PROJECT_SOURCE_DIR}/CGImysql/src SRC_MYSQL)
aux_source_directory(${PROJECT_SOURCE_DIR}/http/src SRC_HTTP)
aux_source_directory(${PROJECT_SOURCE_DIR}/log/src SRC_LOG)
aux_source_directory(${PROJECT_SOURCE_DIR}/logsys/src SRC_LOGSYS)
aux_source_directory(${PROJECT_SOURCE_DIR}/threadpool/src SRC_THREADPOOL)
aux_source_directory(${PROJECT_SOURCE_DIR}/timer/src SRC_TIMER)
aux_source_directory(${PROJECT_SOURCE_DIR}/webserver/src SRC_WEBSERVER)


add_subdirectory(webserver)
add_subdirectory(test_presure)
