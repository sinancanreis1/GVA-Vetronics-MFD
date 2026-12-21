cmake_minimum_required(VERSION 3.20)
project(GVA_Vetronics_MFD VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

function(gva_apply_strict_warnings target_name)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4 /WX)
    else()
        target_compile_options(${target_name} PRIVATE
            -Wall
            -Wextra
            -Wpedantic
            -Wconversion
            -Wshadow
            -Wdouble-promotion
            -Wformat=2
        )
    endif()
endfunction()

# Phase 1: Zero-heap C11 Embedded Protocol Stack (DBC, J1939+BAM, ISO-TP, UDS+Bootloader)
add_library(vetronics_can_stack STATIC
    libs/can_stack/src/crc32.c
    libs/can_stack/src/dbc_codec.c
    libs/can_stack/src/j1939.c
    libs/can_stack/src/isotp.c
    libs/can_stack/src/uds.c
)

target_include_directories(vetronics_can_stack
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/libs/can_stack/include
)
gva_apply_strict_warnings(vetronics_can_stack)

# CTest Verification & Validation Suite
include(CTest)
if(BUILD_TESTING)
    add_executable(test_phase1_can_stack
        tests/test_phase1_can_stack.cpp
    )
    target_link_libraries(test_phase1_can_stack PRIVATE vetronics_can_stack)
    target_compile_definitions(test_phase1_can_stack PRIVATE
        GVA_CONFIG_DIR="${CMAKE_CURRENT_SOURCE_DIR}/config"
    )
    gva_apply_strict_warnings(test_phase1_can_stack)

    add_test(NAME VV_P1_001_DBC_Codec WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase1_can_stack --case dbc)
    add_test(NAME VV_P1_002_J1939_PGNs WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase1_can_stack --case j1939)
    add_test(NAME VV_P1_003_J1939_BAM_MultiFrame WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase1_can_stack --case bam)
    add_test(NAME VV_P1_004_ISOTP_Segmentation WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase1_can_stack --case isotp)
    add_test(NAME VV_P1_005_UDS_Security_DID WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase1_can_stack --case uds_core)
    add_test(NAME VV_P1_006_UDS_DTC_Routine_IBIT WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase1_can_stack --case uds_dtc_ibit)
    add_test(NAME VV_P1_007_UDS_Bootloader_Over_ISOTP WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase1_can_stack --case bootloader)
    add_test(NAME VV_P1_008_ZeroHeap_Performance WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase1_can_stack --case perf)
endif()
