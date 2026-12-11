cmake_minimum_required(VERSION 3.14)
project(TradingSimulator CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# -DSANITIZE=thread (or address) to build with a sanitizer
set(SANITIZE "" CACHE STRING "Sanitizer: thread | address")
add_compile_options(-Wall -Wextra -Wpedantic)
if(SANITIZE)
  add_compile_options(-fsanitize=${SANITIZE} -g -fno-omit-frame-pointer)
  add_link_options(-fsanitize=${SANITIZE})
endif()

find_package(Threads REQUIRED)

add_library(simcore STATIC src/order_book.cpp)
target_include_directories(simcore PUBLIC include)
target_link_libraries(simcore PUBLIC Threads::Threads)

add_executable(trading_sim src/main.cpp)
target_link_libraries(trading_sim PRIVATE simcore)

enable_testing()
add_executable(test_order_book tests/test_order_book.cpp)
target_link_libraries(test_order_book PRIVATE simcore)
add_test(NAME order_book COMMAND test_order_book)
