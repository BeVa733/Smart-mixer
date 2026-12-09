cmake_minimum_required(VERSION 3.16)
project(smart_mixer_protocol_tests LANGUAGES CXX)
enable_testing()

add_executable(protocol_tests
    test_protocol.cpp
    ../../shared/SmartMixerProtocol/src/SmartMixerProtocol.cpp)
target_include_directories(protocol_tests PRIVATE
    ../../shared/SmartMixerProtocol/src)
set_target_properties(protocol_tests PROPERTIES
    CXX_STANDARD 11 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
target_compile_options(protocol_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
option(ENABLE_SANITIZERS "Check parser memory and undefined behavior" OFF)
if(ENABLE_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(protocol_tests PRIVATE
        -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(protocol_tests PRIVATE -fsanitize=address,undefined)
endif()
add_test(NAME protocol_tests COMMAND protocol_tests)

add_executable(link_tests test_link.cpp
    ../../shared/SmartMixerProtocol/src/SmartMixerProtocol.cpp
    ../../shared/SmartMixerProtocol/src/DiagnosticLink.cpp)
target_include_directories(link_tests PRIVATE ../../shared/SmartMixerProtocol/src)
set_target_properties(link_tests PROPERTIES
    CXX_STANDARD 11 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
target_compile_options(link_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
if(ENABLE_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(link_tests PRIVATE
        -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(link_tests PRIVATE -fsanitize=address,undefined)
endif()
add_test(NAME link_tests COMMAND link_tests)

add_executable(execution_tests test_execution.cpp
    ../../shared/SmartMixerExecution/src/ExecutionLink.cpp
    ../../shared/SmartMixerProtocol/src/SmartMixerProtocol.cpp)
target_include_directories(execution_tests PRIVATE
    ../../shared/SmartMixerProtocol/src ../../shared/SmartMixerControl/src
    ../../shared/SmartMixerExecution/src)
set_target_properties(execution_tests PROPERTIES
    CXX_STANDARD 11 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
target_compile_options(execution_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
if(ENABLE_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(execution_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(execution_tests PRIVATE -fsanitize=address,undefined)
endif()
add_test(NAME execution_tests COMMAND execution_tests)

add_executable(execution_baud_tests test_execution_baud.cpp
    ../../shared/SmartMixerExecution/src/ExecutionLink.cpp
    ../../shared/SmartMixerProtocol/src/SmartMixerProtocol.cpp)
target_include_directories(execution_baud_tests PRIVATE
    ../../shared/SmartMixerProtocol/src ../../shared/SmartMixerControl/src
    ../../shared/SmartMixerExecution/src)
set_target_properties(execution_baud_tests PROPERTIES
    CXX_STANDARD 11 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
target_compile_options(execution_baud_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
if(ENABLE_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(execution_baud_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(execution_baud_tests PRIVATE -fsanitize=address,undefined)
endif()
add_test(NAME execution_baud_tests COMMAND execution_baud_tests)

add_executable(catalog_tests test_catalog.cpp ../../shared/SmartMixerStorage/src/PanelCatalog.cpp)
target_include_directories(catalog_tests PRIVATE ../../shared/SmartMixerStorage/src ../../shared/SmartMixerUi/src)
set_target_properties(catalog_tests PROPERTIES CXX_STANDARD 11 CXX_STANDARD_REQUIRED YES CXX_EXTENSIONS NO)
target_compile_options(catalog_tests PRIVATE -Wall -Wextra -Wpedantic -Werror)
if(ENABLE_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(catalog_tests PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(catalog_tests PRIVATE -fsanitize=address,undefined)
endif()
add_test(NAME catalog_tests COMMAND catalog_tests)
