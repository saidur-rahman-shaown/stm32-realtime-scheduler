cmake_minimum_required(VERSION 3.16)
project(phase7_host LANGUAGES C)

get_filename_component(REPO "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_executable(test_sporadic
    test_sporadic.c
    "${REPO}/Application/scheduler_sporadic.c"
    "${REPO}/Application/sporadic_replenishment.c"
    "${REPO}/Application/scheduler_rms.c"
    "${REPO}/Application/tasks.c"
    "${REPO}/Core/Src/workload.c")
target_include_directories(test_sporadic PRIVATE "${REPO}/Application" "${REPO}/Core/Inc")
set_target_properties(test_sporadic PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(test_sporadic PRIVATE -Wall -Wextra -Werror)
endif()
if(UNIX)
    target_link_libraries(test_sporadic PRIVATE m)
endif()

enable_testing()
add_test(NAME sporadic_policy COMMAND test_sporadic)

set(runtime_sources
    test_runtime.c
    "${REPO}/Application/sporadic_runtime.c"
    "${REPO}/Application/scheduler_sporadic.c"
    "${REPO}/Application/sporadic_replenishment.c"
    "${REPO}/Application/metrics.c"
    "${REPO}/Application/tasks.c"
    "${REPO}/Application/aperiodic_queue.c"
    "${REPO}/Core/Src/workload.c")
foreach(target test_sporadic_runtime test_sporadic_overflow)
    add_executable(${target} ${runtime_sources})
    target_include_directories(${target} PRIVATE . ../phase4_host "${REPO}/Application" "${REPO}/Core/Inc")
    target_compile_definitions(${target} PRIVATE REALTIME_SPORADIC_EXPERIMENT)
    set_target_properties(${target} PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED YES C_EXTENSIONS NO)
    if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(${target} PRIVATE -Wall -Wextra -Werror -UNDEBUG)
    endif()
endforeach()
target_compile_definitions(test_sporadic_overflow PRIVATE SPORADIC_EVENT_CAPACITY=1)
add_test(NAME sporadic_runtime_overflow COMMAND test_sporadic_overflow)
add_test(NAME sporadic_runtime COMMAND test_sporadic_runtime)
add_test(NAME sporadic_runtime_overrun COMMAND test_sporadic_runtime overrun)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME sporadic_audit COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/test_audit.py"
             $<TARGET_FILE:test_sporadic_runtime>)
endif()
