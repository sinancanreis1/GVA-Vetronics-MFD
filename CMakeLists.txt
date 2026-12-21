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

# Phase 2: Cross-Platform CAN HAL (Linux SocketCAN + Virtual CAN 2.0B + ASC Logger)
add_library(vetronics_can_hal STATIC
    libs/can_hal/src/can_hal.cpp
    libs/can_hal/src/can_asc_logger.cpp
)
target_include_directories(vetronics_can_hal
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/libs/can_hal/include
)
target_link_libraries(vetronics_can_hal PUBLIC vetronics_can_stack)
gva_apply_strict_warnings(vetronics_can_hal)

# Phase 2: Armored Vehicle 3-ECU Cluster (1500 HP Powerpack, TCU, 24V BMS)
add_library(vetronics_ecu_cluster STATIC
    libs/ecu_cluster/src/ecu_cluster.cpp
)
target_include_directories(vetronics_ecu_cluster
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/libs/ecu_cluster/include
)
target_link_libraries(vetronics_ecu_cluster PUBLIC vetronics_can_hal vetronics_can_stack)
gva_apply_strict_warnings(vetronics_ecu_cluster)

# Phase 2: Central Vetronics Gateway (ISO 26262 Failsafe, BIT, Alarms, UDS/ISO-TP)
add_library(vetronics_gateway_core STATIC
    libs/gateway_core/src/vetronics_gateway.cpp
)
target_include_directories(vetronics_gateway_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/libs/gateway_core/include
)
target_link_libraries(vetronics_gateway_core PUBLIC vetronics_ecu_cluster vetronics_can_hal vetronics_can_stack)
gva_apply_strict_warnings(vetronics_gateway_core)

# Phase 3: NATO NGVA (STANAG 4754) Pub/Sub UDP Backbone & Live Gateway Bridge
add_library(vetronics_ngva_bus STATIC
    libs/ngva_bus/src/ngva_bus.cpp
    libs/ngva_bus/src/ngva_bridge.cpp
)
target_include_directories(vetronics_ngva_bus
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/libs/ngva_bus/include
)
target_link_libraries(vetronics_ngva_bus PUBLIC vetronics_gateway_core)
if(WIN32)
    target_link_libraries(vetronics_ngva_bus PUBLIC ws2_32)
endif()
gva_apply_strict_warnings(vetronics_ngva_bus)

add_executable(vetronics_gateway
    apps/vetronics_gateway/main.cpp
)
target_link_libraries(vetronics_gateway PRIVATE vetronics_ngva_bus)
gva_apply_strict_warnings(vetronics_gateway)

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

    add_executable(test_phase2_gateway
        tests/test_phase2_gateway.cpp
    )
    target_link_libraries(test_phase2_gateway PRIVATE vetronics_gateway_core)
    gva_apply_strict_warnings(test_phase2_gateway)

    add_test(NAME VV_P2_001_CAN_Arbitration_SocketCAN WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase2_gateway --case arb)
    add_test(NAME VV_P2_002_3ECU_Normal_Operation WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase2_gateway --case normal)
    add_test(NAME VV_P2_003_ISO26262_TCU_Watchdog_LimpHome WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase2_gateway --case watchdog)
    add_test(NAME VV_P2_004_MultiFault_BAM_And_Fire_EStop WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase2_gateway --case fire_bam)
    add_test(NAME VV_P2_005_ASC_Record_And_Replay WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase2_gateway --case asc_replay)
    add_test(NAME VV_P2_006_Live_UDS_Over_VirtualCAN WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase2_gateway --case live_uds)

    add_executable(test_phase3_ngva
        tests/test_phase3_ngva.cpp
    )
    target_link_libraries(test_phase3_ngva PRIVATE vetronics_ngva_bus)
    gva_apply_strict_warnings(test_phase3_ngva)

    add_test(NAME VV_P3_001_NGVA_Wire_Codec_CRC32 WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase3_ngva --case wire)
    add_test(NAME VV_P3_002_NGVA_UDP_PubSub_Latency WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase3_ngva --case udp)
    add_test(NAME VV_P3_003_NGVA_CrewCommand_Control WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase3_ngva --case cmd)
    add_test(NAME VV_P3_004_NGVA_UDS_Bootloader_Bridge WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} COMMAND test_phase3_ngva --case uds_flash)
endif()
