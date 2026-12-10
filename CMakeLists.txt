cmake_minimum_required(VERSION 3.22)

#
# This file is generated only once,
# and is not re-generated if converter is called multiple times.
#
# User is free to modify the file as much as necessary
#

# Setup compiler settings
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)


# Define the build type
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif()

# Set the project name
set(CMAKE_PROJECT_NAME Realtime_Project)

# Enable compile command to ease indexing with e.g. clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS TRUE)

# Core project settings
project(${CMAKE_PROJECT_NAME})
message("Build type: " ${CMAKE_BUILD_TYPE})

# Enable CMake support for ASM and C languages
enable_language(C ASM)

# Create an executable object type
add_executable(${CMAKE_PROJECT_NAME})

# Add STM32CubeMX generated sources
add_subdirectory(cmake/stm32cubemx)

# Link directories setup
target_link_directories(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined library search paths
)

# Add sources to executable
target_sources(${CMAKE_PROJECT_NAME} PRIVATE
    Core/Src/trace.c
    Core/Src/timebase.c
    Application/experiment.c
)

# Add include paths
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE
    Application
)

# Add project symbols (macros)
target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
    # Add user defined symbols
)

set(REALTIME_EXPERIMENT "sporadic" CACHE STRING "Firmware experiment")
set(REALTIME_PHASE8_CONFIG "" CACHE FILEPATH "Validated Phase 8 generated configuration header")
if(REALTIME_PHASE8_CONFIG)
    if(NOT REALTIME_EXPERIMENT MATCHES "^(background|sporadic)$")
        message(FATAL_ERROR "Phase 8 requires background or sporadic mode")
    endif()
    configure_file("${REALTIME_PHASE8_CONFIG}" "${CMAKE_CURRENT_BINARY_DIR}/phase8_generated.h" COPYONLY)
    target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE REALTIME_PHASE8)
endif()
set_property(CACHE REALTIME_EXPERIMENT PROPERTY STRINGS wiring workload preemption rms aperiodic_arrival background sporadic)
set(REALTIME_SPORADIC_PROFILE "A" CACHE STRING "Sporadic Server budget profile (A or B)")
set_property(CACHE REALTIME_SPORADIC_PROFILE PROPERTY STRINGS A B)
set(REALTIME_SPORADIC_MIN_USEFUL_CYCLES "65536" CACHE STRING "Minimum cycles above the Sporadic Server guard")
option(REALTIME_BACKGROUND_CHUNKED "Use the shared chunked workload for a Phase 7 comparison" OFF)
set(REALTIME_ARRIVAL_MODEL "deterministic" CACHE STRING "Arrival model")
set_property(CACHE REALTIME_ARRIVAL_MODEL PROPERTY STRINGS deterministic poisson burst)
set(REALTIME_ARRIVAL_TEST "drain" CACHE STRING "Arrival verification profile")
set_property(CACHE REALTIME_ARRIVAL_TEST PROPERTY STRINGS drain saturation mixed)
set(REALTIME_ARRIVAL_TRACE_JOBS "1000" CACHE STRING "Number of planned aperiodic arrivals")
set(REALTIME_BACKGROUND_DURATION_US "1000000" CACHE STRING "Background measurement duration in microseconds")

if(REALTIME_EXPERIMENT MATCHES "^(workload|preemption|rms|aperiodic_arrival|background|sporadic)$")
    target_sources(${CMAKE_PROJECT_NAME} PRIVATE
        Core/Src/cycle_counter.c
        Core/Src/workload.c
        Application/tasks.c
        Application/workload_calibration.c
    )
    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE REALTIME_BUILD_TYPE="$<CONFIG>")
    if(REALTIME_EXPERIMENT MATCHES "^(preemption|rms|background|sporadic)$" OR
       (REALTIME_EXPERIMENT STREQUAL "aperiodic_arrival" AND REALTIME_ARRIVAL_TEST STREQUAL "mixed"))
        target_sources(${CMAKE_PROJECT_NAME} PRIVATE
            Application/scheduler.c
            Application/scheduler_trace.c
            Application/metrics.c
        )
        target_compile_definitions(FreeRTOS PRIVATE REALTIME_SCHEDULER_TRACE)
        target_include_directories(FreeRTOS PRIVATE Application)
        if(NOT REALTIME_EXPERIMENT STREQUAL "preemption")
            target_sources(${CMAKE_PROJECT_NAME} PRIVATE
                Application/scheduler_rms.c
                Application/periodic_release.c
                Application/periodic_telemetry.c
                Application/rms_experiment.c
            )
        endif()
    endif()

    if(REALTIME_EXPERIMENT STREQUAL "workload")
        target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE REALTIME_WORKLOAD_EXPERIMENT)
    elseif(REALTIME_EXPERIMENT STREQUAL "preemption")
        target_sources(${CMAKE_PROJECT_NAME} PRIVATE Application/tim2_alarm.c)
        target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE REALTIME_PREEMPTION_EXPERIMENT)
    else()
        target_sources(${CMAKE_PROJECT_NAME} PRIVATE
            Application/tim2_alarm.c
            Application/tim2_dispatch.c
            Application/uart_dma_tx.c
        )
        if(REALTIME_EXPERIMENT STREQUAL "rms")
            target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE REALTIME_RMS_EXPERIMENT)
        else()
            if(NOT REALTIME_ARRIVAL_MODEL MATCHES "^(deterministic|poisson|burst)$" OR
               NOT REALTIME_ARRIVAL_TEST MATCHES "^(drain|saturation|mixed)$" OR
               NOT REALTIME_ARRIVAL_TRACE_JOBS MATCHES "^[1-9][0-9]*$")
                message(FATAL_ERROR "Invalid arrival model, test profile, or trace job count")
            endif()
            string(TOUPPER "${REALTIME_ARRIVAL_MODEL}" arrival_model)
            string(TOUPPER "${REALTIME_ARRIVAL_TEST}" arrival_test)
            target_sources(${CMAKE_PROJECT_NAME} PRIVATE
                Application/aperiodic_arrival.c
                Application/aperiodic_queue.c
            )
            target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE
                REALTIME_ARRIVAL_MODEL=ARRIVAL_${arrival_model}
                REALTIME_ARRIVAL_TRACE_JOBS=${REALTIME_ARRIVAL_TRACE_JOBS}
            )
            if(REALTIME_EXPERIMENT STREQUAL "background")
                if(NOT REALTIME_BACKGROUND_DURATION_US MATCHES "^[1-9][0-9]*$" OR
                   REALTIME_BACKGROUND_DURATION_US GREATER 2147478647)
                    message(FATAL_ERROR "REALTIME_BACKGROUND_DURATION_US exceeds the TIM2 window or is invalid")
                endif()
                target_sources(${CMAKE_PROJECT_NAME} PRIVATE
                    Application/scheduler_background.c
                    Application/background_experiment.c
                )
                target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE REALTIME_BACKGROUND_EXPERIMENT
                    REALTIME_BACKGROUND_DURATION_US=${REALTIME_BACKGROUND_DURATION_US})
                if(REALTIME_BACKGROUND_CHUNKED)
                    target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE REALTIME_BACKGROUND_CHUNKED)
                endif()
            elseif(REALTIME_EXPERIMENT STREQUAL "sporadic")
                if(NOT REALTIME_SPORADIC_PROFILE MATCHES "^[AB]$")
                    message(FATAL_ERROR "REALTIME_SPORADIC_PROFILE must be A or B")
                endif()
                if(REALTIME_SPORADIC_PROFILE STREQUAL "B")
                    set(sporadic_budget 2500)
                else()
                    set(sporadic_budget 2000)
                endif()
                if(NOT REALTIME_SPORADIC_MIN_USEFUL_CYCLES MATCHES "^[1-9][0-9]*$" OR
                   REALTIME_SPORADIC_MIN_USEFUL_CYCLES LESS 16384 OR
                   REALTIME_SPORADIC_MIN_USEFUL_CYCLES GREATER 327232)
                    message(FATAL_ERROR "Sporadic useful grant threshold must be 16384..327232 cycles")
                endif()
                target_sources(${CMAKE_PROJECT_NAME} PRIVATE
                    Application/background_experiment.c
                    Application/sporadic_experiment.c
                    Application/sporadic_runtime.c
                    Application/scheduler_sporadic.c
                    Application/sporadic_replenishment.c
                )
                target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE REALTIME_SPORADIC_EXPERIMENT
                    REALTIME_SPORADIC_BUDGET_US=${sporadic_budget}
                    REALTIME_SPORADIC_MIN_USEFUL_CYCLES=${REALTIME_SPORADIC_MIN_USEFUL_CYCLES})
            else()
                target_sources(${CMAKE_PROJECT_NAME} PRIVATE Application/aperiodic_experiment.c)
                target_compile_definitions(${CMAKE_PROJECT_NAME} PRIVATE REALTIME_APERIODIC_EXPERIMENT
                    REALTIME_ARRIVAL_${arrival_test})
            endif()
        endif()
    endif()
elseif(NOT REALTIME_EXPERIMENT STREQUAL "wiring")
    message(FATAL_ERROR "Invalid REALTIME_EXPERIMENT")
endif()

# Remove wrong libob.a library dependency when using cpp files
list(REMOVE_ITEM CMAKE_C_IMPLICIT_LINK_LIBRARIES ob)

# Add linked libraries
target_link_libraries(${CMAKE_PROJECT_NAME}
    stm32cubemx

    # Add user defined libraries
)

add_custom_command(TARGET ${CMAKE_PROJECT_NAME} POST_BUILD
    BYPRODUCTS "${CMAKE_PROJECT_NAME}.hex" "${CMAKE_PROJECT_NAME}.bin"
    COMMAND "${CMAKE_OBJCOPY}" -O ihex "$<TARGET_FILE:${CMAKE_PROJECT_NAME}>" "${CMAKE_PROJECT_NAME}.hex"
    COMMAND "${CMAKE_OBJCOPY}" -O binary "$<TARGET_FILE:${CMAKE_PROJECT_NAME}>" "${CMAKE_PROJECT_NAME}.bin"
    COMMENT "Generating Intel HEX and raw binary firmware"
    VERBATIM
)
