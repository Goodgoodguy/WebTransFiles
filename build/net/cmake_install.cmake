# Install script for directory: /home/yang/Cppproject/APPProject/lesson29_file_manager/net

# Set the install prefix
if(NOT DEFINED CMAKE_INSTALL_PREFIX)
  set(CMAKE_INSTALL_PREFIX "/usr/local")
endif()
string(REGEX REPLACE "/$" "" CMAKE_INSTALL_PREFIX "${CMAKE_INSTALL_PREFIX}")

# Set the install configuration name.
if(NOT DEFINED CMAKE_INSTALL_CONFIG_NAME)
  if(BUILD_TYPE)
    string(REGEX REPLACE "^[^A-Za-z0-9_]+" ""
           CMAKE_INSTALL_CONFIG_NAME "${BUILD_TYPE}")
  else()
    set(CMAKE_INSTALL_CONFIG_NAME "Debug")
  endif()
  message(STATUS "Install configuration: \"${CMAKE_INSTALL_CONFIG_NAME}\"")
endif()

# Set the component getting installed.
if(NOT CMAKE_INSTALL_COMPONENT)
  if(COMPONENT)
    message(STATUS "Install component: \"${COMPONENT}\"")
    set(CMAKE_INSTALL_COMPONENT "${COMPONENT}")
  else()
    set(CMAKE_INSTALL_COMPONENT)
  endif()
endif()

# Install shared libraries without execute permission?
if(NOT DEFINED CMAKE_INSTALL_SO_NO_EXE)
  set(CMAKE_INSTALL_SO_NO_EXE "1")
endif()

# Is this installation the result of a crosscompile?
if(NOT DEFINED CMAKE_CROSSCOMPILING)
  set(CMAKE_CROSSCOMPILING "FALSE")
endif()

if("x${CMAKE_INSTALL_COMPONENT}x" STREQUAL "xUnspecifiedx" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "/home/yang/Cppproject/APPProject/lesson29_file_manager/build/lib/libmymuduo_net.a")
endif()

if("x${CMAKE_INSTALL_COMPONENT}x" STREQUAL "xUnspecifiedx" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/mymuduo/net" TYPE FILE FILES
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/Acceptor.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/Buffer.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/Channel.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/Connector.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/EventLoop.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/EventLoopThread.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/EventLoopThreadPool.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/InetAddress.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/Poller.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/poller/PollPoller.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/poller/EPollPoller.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/Socket.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/SocketsOps.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/TcpConnection.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/TcpServer.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/TcpClient.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/Timer.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/TimerId.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/net/TimerQueue.h"
    )
endif()

