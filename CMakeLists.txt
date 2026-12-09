cmake_minimum_required(VERSION 3.15)
project(ServiceRegisterDiscovery LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(VCPKG_TRIPLET "x64-linux" CACHE STRING "vcpkg x64-linux")
set(CMAKE_PREFIX_PATH ${CMAKE_CURRENT_SOURCE_DIR}/../vcpkg_installed/${VCPKG_TRIPLET} ${CMAKE_PREFIX_PATH})
set(CMAKE_TOOLCHAIN_FILE "${CMAKE_CURRENT_SOURCE_DIR}/vcpkg/scripts/buildsystems/vcpkg.cmake" CACHE STRING "Vcpkg toolchain file")

# 寻找依赖 (依赖名称取决于你在 vcpkg 中安装的包)
find_package(Protobuf CONFIG REQUIRED)
find_package(etcd-cpp-api CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)


# 收集源文件
set(SOURCES
    sample.cpp
    Impl/Etcd/etcd_impl.cpp
)

# 创建可执行文件
add_executable(${PROJECT_NAME} ${SOURCES})

# 指定头文件搜索路径
target_include_directories(${PROJECT_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/Interface
    ${CMAKE_CURRENT_SOURCE_DIR}/Impl/Etcd
)

# 链接依赖库
target_link_libraries(${PROJECT_NAME} PRIVATE
    etcd-cpp-api
    nlohmann_json::nlohmann_json
)

# 如果是 Linux/Mac，etcd-cpp-apiv3 还需要 pthread
if(UNIX)
    target_link_libraries(${PROJECT_NAME} PRIVATE pthread)
endif()