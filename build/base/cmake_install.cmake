# Install script for directory: /home/yang/Cppproject/APPProject/lesson29_file_manager/base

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
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/lib" TYPE STATIC_LIBRARY FILES "/home/yang/Cppproject/APPProject/lesson29_file_manager/build/lib/libmymuduo_base.a")
endif()

if("x${CMAKE_INSTALL_COMPONENT}x" STREQUAL "xUnspecifiedx" OR NOT CMAKE_INSTALL_COMPONENT)
  file(INSTALL DESTINATION "${CMAKE_INSTALL_PREFIX}/include/mymuduo/base" TYPE FILE FILES
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/Version.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/Types.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/copyable.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/noncopyable.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/StringPiece.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/Timestamp.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/Date.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/TimeZone.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/Exception.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/Atomic.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/Mutex.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/Condition.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/Singleton.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/ThreadLocal.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/ThreadLocalSingleton.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/CurrentThread.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/LogStream.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/Logging.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/Thread.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/CountDownLatch.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/ThreadPool.h"
    "/home/yang/Cppproject/APPProject/lesson29_file_manager/base/WeakCallback.h"
    )
endif()

