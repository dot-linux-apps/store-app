# SPDX-FileCopyrightText: 2026 Dot
# SPDX-License-Identifier: BSD-3-Clause

cmake_minimum_required(VERSION 3.16)

project(dot-store VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(GNUInstallDirs)
include(CTest)

find_package(DotToolkit REQUIRED)
find_package(DotClients REQUIRED COMPONENTS store)

add_executable(${PROJECT_NAME}
    src/main.cpp
    src/storewindow.cpp
    src/views.cpp
)
target_include_directories(${PROJECT_NAME} PRIVATE src)
target_compile_definitions(${PROJECT_NAME} PRIVATE STORE_VERSION="${PROJECT_VERSION}")
target_link_libraries(${PROJECT_NAME} PRIVATE Dot::Toolkit Dot::StoreClient)

install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

dot_add_translations(dot-store SOURCES src DESKTOP_FILES dot-store.desktop)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/dot-store.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
