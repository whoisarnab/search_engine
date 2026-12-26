cmake_minimum_required(VERSION 3.20)
project(MiniSearch VERSION 0.1.0 LANGUAGES CXX)

option(MINISEARCH_BUILD_BENCHMARKS "Build MiniSearch performance benchmarks" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)
include(FetchContent)
find_package(CURL REQUIRED)
find_package(SQLite3 REQUIRED)
find_package(httplib CONFIG QUIET)

if(NOT TARGET httplib::httplib)
    set(HTTPLIB_TEST OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(
        cpp-httplib
        GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
        GIT_TAG v0.18.3
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(cpp-httplib)
endif()

if(TARGET SQLite3::SQLite3)
    set(MINISEARCH_SQLITE_TARGET SQLite3::SQLite3)
else()
    set(MINISEARCH_SQLITE_TARGET SQLite::SQLite3)
endif()

add_library(minisearch_text
    src/text_processor.cpp
)
target_include_directories(minisearch_text PUBLIC include)
target_compile_options(minisearch_text PRIVATE -Wall -Wextra -Wpedantic)

add_library(minisearch_crawler
    src/crawler/crawler.cpp
    src/crawler/html_parser.cpp
    src/crawler/robots.cpp
)
target_include_directories(minisearch_crawler PUBLIC include)
target_link_libraries(minisearch_crawler PUBLIC CURL::libcurl minisearch_text)
target_compile_options(minisearch_crawler PRIVATE -Wall -Wextra -Wpedantic)

add_library(minisearch_index
    src/inverted_index.cpp
)
target_include_directories(minisearch_index PUBLIC include)
target_link_libraries(minisearch_index PUBLIC minisearch_text)
target_compile_options(minisearch_index PRIVATE -Wall -Wextra -Wpedantic)

add_library(minisearch_storage
    src/sqlite_storage.cpp
)
target_include_directories(minisearch_storage PUBLIC include)
target_link_libraries(minisearch_storage PUBLIC minisearch_index ${MINISEARCH_SQLITE_TARGET})
target_compile_options(minisearch_storage PRIVATE -Wall -Wextra -Wpedantic)

add_library(minisearch_search
    src/query_processor.cpp
    src/ranking.cpp
    src/search.cpp
)
target_include_directories(minisearch_search PUBLIC include)
target_link_libraries(minisearch_search PUBLIC minisearch_storage)
target_compile_options(minisearch_search PRIVATE -Wall -Wextra -Wpedantic)

add_library(minisearch_api
    src/api.cpp
)
target_include_directories(minisearch_api PUBLIC include)
target_link_libraries(minisearch_api PUBLIC minisearch_search httplib::httplib)
target_compile_options(minisearch_api PRIVATE -Wall -Wextra -Wpedantic)

add_executable(minisearch-crawl app/crawl_main.cpp)
target_link_libraries(minisearch-crawl PRIVATE minisearch_crawler minisearch_storage)

add_executable(minisearch-server app/server_main.cpp)
target_link_libraries(minisearch-server PRIVATE minisearch_api)
target_compile_definitions(
    minisearch-server PRIVATE
    MINISEARCH_FRONTEND_DIR="${CMAKE_CURRENT_SOURCE_DIR}/frontend"
)

if(MINISEARCH_BUILD_BENCHMARKS)
    add_executable(minisearch-benchmarks benchmarks/performance_benchmarks.cpp)
    target_link_libraries(
        minisearch-benchmarks PRIVATE
        minisearch_crawler minisearch_search httplib::httplib
    )
endif()

if(BUILD_TESTING)
    add_executable(crawler_tests tests/crawler_tests.cpp)
    target_link_libraries(crawler_tests PRIVATE minisearch_crawler httplib::httplib)
    add_test(NAME crawler_tests COMMAND crawler_tests)

    add_executable(text_processing_tests tests/text_processing_tests.cpp)
    target_link_libraries(text_processing_tests PRIVATE minisearch_crawler)
    add_test(NAME text_processing_tests COMMAND text_processing_tests)

    add_executable(inverted_index_tests tests/inverted_index_tests.cpp)
    target_link_libraries(inverted_index_tests PRIVATE minisearch_index)
    add_test(NAME inverted_index_tests COMMAND inverted_index_tests)

    add_executable(sqlite_storage_tests tests/sqlite_storage_tests.cpp)
    target_link_libraries(sqlite_storage_tests PRIVATE minisearch_storage)
    add_test(NAME sqlite_storage_tests COMMAND sqlite_storage_tests)

    add_executable(search_tests tests/search_tests.cpp)
    target_link_libraries(search_tests PRIVATE minisearch_search)
    add_test(NAME search_tests COMMAND search_tests)

    add_executable(api_tests tests/api_tests.cpp)
    target_link_libraries(api_tests PRIVATE minisearch_api)
    add_test(NAME api_tests COMMAND api_tests)
endif()
