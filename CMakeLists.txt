cmake_minimum_required(VERSION 3.16)
project(MyChessBot VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Add your source files here
set(SOURCES
    src/main.cpp
    src/Board/Board.cpp
    src/Movegen/Movegen.cpp
    src/Uci/Uci.cpp
)

# Add any additional dependencies here
set(DEPENDENCIES
    # Add your dependencies here
)

add_executable(MyChessBot ${SOURCES})
target_include_directories(MyChessBot PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src         # Bitboard.h, Moves.h, Attacks.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Board   # Board.h
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Movegen # Movegen.h
)
target_link_libraries(MyChessBot ${DEPENDENCIES})

# Optimization level is owned by CMAKE_BUILD_TYPE (Release -> -O3 for clang/gcc).
# Do not add per-target -O flags: they come last on the command line and would
# silently override the build type's optimization.
