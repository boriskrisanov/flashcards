cmake_minimum_required(VERSION 3.21)
project(flashcards VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
qt_standard_project_setup()

qt_add_executable(flashcards
    src/main.cpp
    src/MainWindow.cpp
    src/MainWindow.h
)
target_link_libraries(flashcards PRIVATE Qt6::Widgets)
