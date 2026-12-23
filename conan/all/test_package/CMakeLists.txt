cmake_minimum_required(VERSION 3.28)
project(test_package CXX)

find_package(piper REQUIRED)
add_executable(test_package main.cc)
target_link_libraries(test_package PRIVATE piper::piper_engine)
