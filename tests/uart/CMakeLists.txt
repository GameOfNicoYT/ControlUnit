cmake_minimum_required(VERSION 3.22)
project(ControlUnitUartTests LANGUAGES CXX)

enable_testing()

set(transport_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../source/libraries/custom/Communication")
set(crypto_dir "${transport_dir}/../Crypto")
set(moxa_sources
    "${transport_dir}/UartTransport.cpp"
    "${transport_dir}/TxQueue.cpp"
    "${transport_dir}/MoxaFrame.cpp"
    "${crypto_dir}/Crypto.cpp"
)
add_executable(uart_transport_test UartTransportTest.cpp ${moxa_sources})
target_include_directories(uart_transport_test PRIVATE fakes "${transport_dir}" "${crypto_dir}")
target_compile_features(uart_transport_test PRIVATE cxx_std_17)

add_test(NAME uart-transport COMMAND uart_transport_test)

set(app_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../source/app")
set(custom_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../source/libraries/custom")
set(core_inc "${CMAKE_CURRENT_SOURCE_DIR}/../../source/libraries/core/Core/Inc")
function(add_uart_rail_test target test_name)
    add_executable(${target}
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
    target_include_directories(${target} PRIVATE
        fakes "${app_dir}" "${custom_dir}" "${core_inc}" "${crypto_dir}"
    )
    target_compile_features(${target} PRIVATE cxx_std_17)
    add_test(NAME ${test_name} COMMAND ${target})
endfunction()

add_uart_rail_test(uart_rail_integration_test uart-rail-integration)
add_uart_rail_test(uart_rail_v2_integration_test uart-rail-v2-integration)
target_compile_definitions(uart_rail_v2_integration_test PRIVATE CONTROLUNIT_DEBUG_USART1)
