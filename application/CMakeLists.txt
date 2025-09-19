set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 添加application库（包含DatabaseManager实现）
add_library(mymuduo_application
        AuthManager.cc
        DatabaseManager.cc
        FileManager.cc
        ShareManager.cc)
# 设置头文件路径（当前目录包含DatabaseManager.h）
target_include_directories(mymuduo_application PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(http_upload http_upload.cc)
# 手动添加stdc++fs
target_link_libraries(http_upload
        mymuduo_net
        mymuduo_application
        stdc++fs 
        mysqlclient)

add_executable(route_test route_test.cc)
add_executable(shareManger_test shareManger_test.cc)
target_link_libraries(shareManger_test
        mymuduo_net
        mymuduo_application
        stdc++fs 
        mysqlclient)