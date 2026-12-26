# CMake generated Testfile for 
# Source directory: /Users/arnabbarman/Desktop/search_engine
# Build directory: /Users/arnabbarman/Desktop/search_engine/build-clean
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test("crawler_tests" "/Users/arnabbarman/Desktop/search_engine/build-clean/crawler_tests")
set_tests_properties("crawler_tests" PROPERTIES  _CMAKE_TEST_BUILD_DEPENDS "/Users/arnabbarman/Desktop/search_engine/build-clean/crawler_tests" _BACKTRACE_TRIPLES "/Users/arnabbarman/Desktop/search_engine/CMakeLists.txt;89;add_test;/Users/arnabbarman/Desktop/search_engine/CMakeLists.txt;0;")
add_test("text_processing_tests" "/Users/arnabbarman/Desktop/search_engine/build-clean/text_processing_tests")
set_tests_properties("text_processing_tests" PROPERTIES  _CMAKE_TEST_BUILD_DEPENDS "/Users/arnabbarman/Desktop/search_engine/build-clean/text_processing_tests" _BACKTRACE_TRIPLES "/Users/arnabbarman/Desktop/search_engine/CMakeLists.txt;93;add_test;/Users/arnabbarman/Desktop/search_engine/CMakeLists.txt;0;")
add_test("inverted_index_tests" "/Users/arnabbarman/Desktop/search_engine/build-clean/inverted_index_tests")
set_tests_properties("inverted_index_tests" PROPERTIES  _CMAKE_TEST_BUILD_DEPENDS "/Users/arnabbarman/Desktop/search_engine/build-clean/inverted_index_tests" _BACKTRACE_TRIPLES "/Users/arnabbarman/Desktop/search_engine/CMakeLists.txt;97;add_test;/Users/arnabbarman/Desktop/search_engine/CMakeLists.txt;0;")
add_test("sqlite_storage_tests" "/Users/arnabbarman/Desktop/search_engine/build-clean/sqlite_storage_tests")
set_tests_properties("sqlite_storage_tests" PROPERTIES  _CMAKE_TEST_BUILD_DEPENDS "/Users/arnabbarman/Desktop/search_engine/build-clean/sqlite_storage_tests" _BACKTRACE_TRIPLES "/Users/arnabbarman/Desktop/search_engine/CMakeLists.txt;101;add_test;/Users/arnabbarman/Desktop/search_engine/CMakeLists.txt;0;")
add_test("search_tests" "/Users/arnabbarman/Desktop/search_engine/build-clean/search_tests")
set_tests_properties("search_tests" PROPERTIES  _CMAKE_TEST_BUILD_DEPENDS "/Users/arnabbarman/Desktop/search_engine/build-clean/search_tests" _BACKTRACE_TRIPLES "/Users/arnabbarman/Desktop/search_engine/CMakeLists.txt;105;add_test;/Users/arnabbarman/Desktop/search_engine/CMakeLists.txt;0;")
add_test("api_tests" "/Users/arnabbarman/Desktop/search_engine/build-clean/api_tests")
set_tests_properties("api_tests" PROPERTIES  _CMAKE_TEST_BUILD_DEPENDS "/Users/arnabbarman/Desktop/search_engine/build-clean/api_tests" _BACKTRACE_TRIPLES "/Users/arnabbarman/Desktop/search_engine/CMakeLists.txt;109;add_test;/Users/arnabbarman/Desktop/search_engine/CMakeLists.txt;0;")
subdirs("_deps/cpp-httplib-build")
