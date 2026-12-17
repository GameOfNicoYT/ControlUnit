cmake_minimum_required(VERSION 3.22)
project(ControlUnitUartTests LANGUAGES CXX)

enable_testing()

set(custom_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../source/libraries/custom")
set(transport_dir "${custom_dir}/Communication")
set(crypto_dir "${transport_dir}/../Crypto")
set(moxa_sources
    "${transport_dir}/UartTransport.cpp"
    "${transport_dir}/TxQueue.cpp"
    "${transport_dir}/MoxaFrame.cpp"
    "${crypto_dir}/Crypto.cpp"
)
add_executable(uart_transport_test UartTransportTest.cpp ${moxa_sources})
target_include_directories(uart_transport_test PRIVATE fakes "${custom_dir}" "${transport_dir}" "${crypto_dir}")
target_compile_features(uart_transport_test PRIVATE cxx_std_17)

add_test(NAME uart-transport COMMAND uart_transport_test)

set(app_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../source/app")
set(integration_sources
    UartRailIntegrationTest.cpp
    "${app_dir}/ControlUnit.cpp"
    "${custom_dir}/ControlUnit.cpp"
    ${moxa_sources}
    "${transport_dir}/DevMode.cpp"
    "${custom_dir}/Rails/SignalGenerator.cpp"
    "${custom_dir}/Rails/RailPower.cpp"
    "${custom_dir}/Rails/RailPowerLowLevel.cpp"
    "${custom_dir}/Rails/CurrentSensors.cpp"
    "${custom_dir}/Rails/RailShortCircuitDetector.cpp"
)
function(add_integration_target target board)
    add_executable(${target} ${integration_sources})
    target_include_directories(${target} PRIVATE
        fakes "${app_dir}" "${custom_dir}" "${crypto_dir}"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../source/hardware/${board}/Core/Inc"
    )
    target_compile_features(${target} PRIVATE cxx_std_17)
endfunction()

add_integration_target(uart_rail_integration_test V1)
add_integration_target(uart_rail_v2_test V2)
target_compile_definitions(uart_rail_v2_test PRIVATE STM32G070xx CONTROLUNIT_SEPARATE_DEBUG)
add_test(NAME uart-rail-v2 COMMAND uart_rail_v2_test)
add_test(NAME uart-rail-integration COMMAND uart_rail_integration_test)
add_test(NAME uart-rail-live-control COMMAND uart_rail_integration_test --live-control)
add_test(NAME uart-rail-current-loss COMMAND uart_rail_integration_test --current-loss)
add_test(NAME uart-rail-v2-live-control COMMAND uart_rail_v2_test --live-control)
add_test(NAME uart-rail-v2-current-loss COMMAND uart_rail_v2_test --current-loss)

add_integration_target(uart_rail_v1_split_test V1)
target_compile_definitions(uart_rail_v1_split_test PRIVATE CONTROLUNIT_DEBUG_USART1 CONTROLUNIT_SEPARATE_DEBUG)
add_test(NAME uart-rail-v1-split COMMAND uart_rail_v1_split_test)
add_integration_target(uart_rail_v2_shared_test V2)
target_compile_definitions(uart_rail_v2_shared_test PRIVATE STM32G070xx)
add_test(NAME uart-rail-v2-shared COMMAND uart_rail_v2_shared_test)
