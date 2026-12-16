cmake_minimum_required(VERSION 3.21)
project(flashcards VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Sql)
qt_standard_project_setup()

# Data layer, shared by the app and the tests.
add_library(flashcards_core STATIC
    src/Database.cpp
    src/Database.h
    src/Decks.cpp
    src/Decks.h
    src/Cards.cpp
    src/Cards.h
    src/CardTableModel.cpp
    src/CardTableModel.h
    src/Fsrs.cpp
    src/Fsrs.h
    src/Study.cpp
    src/Study.h
    src/CardInfo.cpp
    src/CardInfo.h
    src/AppSettings.cpp
    src/AppSettings.h
)
target_include_directories(flashcards_core PUBLIC src)
target_link_libraries(flashcards_core PUBLIC Qt6::Sql)

qt_add_executable(flashcards
    src/main.cpp
    src/MainWindow.cpp
    src/MainWindow.h
    src/CardBrowser.cpp
    src/CardBrowser.h
    src/AddCardDialog.cpp
    src/AddCardDialog.h
    src/StudyView.cpp
    src/StudyView.h
    src/CardInfoView.cpp
    src/CardInfoView.h
    src/SettingsView.cpp
    src/SettingsView.h
)
target_link_libraries(flashcards PRIVATE flashcards_core Qt6::Widgets)

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 REQUIRED COMPONENTS Test)
    qt_add_executable(tst_database tests/tst_database.cpp)
    target_link_libraries(tst_database PRIVATE flashcards_core Qt6::Test)
    add_test(NAME tst_database COMMAND tst_database)

    qt_add_executable(tst_decks tests/tst_decks.cpp)
    target_link_libraries(tst_decks PRIVATE flashcards_core Qt6::Test)
    add_test(NAME tst_decks COMMAND tst_decks)

    qt_add_executable(tst_cards tests/tst_cards.cpp)
    target_link_libraries(tst_cards PRIVATE flashcards_core Qt6::Test)
    add_test(NAME tst_cards COMMAND tst_cards)

    qt_add_executable(tst_fsrs tests/tst_fsrs.cpp)
    target_link_libraries(tst_fsrs PRIVATE flashcards_core Qt6::Test)
    add_test(NAME tst_fsrs COMMAND tst_fsrs)

    qt_add_executable(tst_study tests/tst_study.cpp)
    target_link_libraries(tst_study PRIVATE flashcards_core Qt6::Test)
    add_test(NAME tst_study COMMAND tst_study)

    qt_add_executable(tst_cardinfo tests/tst_cardinfo.cpp)
    target_link_libraries(tst_cardinfo PRIVATE flashcards_core Qt6::Test)
    add_test(NAME tst_cardinfo COMMAND tst_cardinfo)

    qt_add_executable(tst_settings tests/tst_settings.cpp)
    target_link_libraries(tst_settings PRIVATE flashcards_core Qt6::Test)
    add_test(NAME tst_settings COMMAND tst_settings)
endif()
