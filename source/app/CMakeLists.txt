# The board project creates the firmware target and stm32cubemx first.
add_subdirectory(../libraries/custom ${CMAKE_CURRENT_BINARY_DIR}/custom)
target_sources(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/ControlUnit.cpp)
target_include_directories(${CMAKE_PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(${CMAKE_PROJECT_NAME} stm32cubemx controlunit_custom)
