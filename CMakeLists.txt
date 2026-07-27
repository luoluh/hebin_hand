cmake_minimum_required(VERSION 3.10)
project(HandControlDemo)

set(CMAKE_CXX_STANDARD 11)
set(CMAKE_C_STANDARD 99)

set(HAND_CONTROLLER_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/include)
set(HAND_CONTROLLER_LIB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/lib)
set(SOEM_INCLUDE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/soem_deps/include)
set(SOEM_LIB_DIR ${CMAKE_CURRENT_SOURCE_DIR}/soem_deps/lib)

include_directories(
    ${HAND_CONTROLLER_INCLUDE_DIR}
    ${SOEM_INCLUDE_DIR}
)

link_directories(
    ${HAND_CONTROLLER_LIB_DIR}
    ${SOEM_LIB_DIR}
)


# ============================================
# 编译示例程序
# ============================================
file(GLOB EXAMPLE_SOURCES "examples/*.cpp" "examples/*.c")

foreach(EXAMPLE_SOURCE ${EXAMPLE_SOURCES})
    get_filename_component(EXAMPLE_NAME ${EXAMPLE_SOURCE} NAME_WE)
    add_executable(${EXAMPLE_NAME} ${EXAMPLE_SOURCE})
    target_link_libraries(${EXAMPLE_NAME}
        hand_controller
        soem
        pthread
        rt
    )
    set_target_properties(${EXAMPLE_NAME} PROPERTIES
        LINK_FLAGS "-Wl,--disable-new-dtags -Wl,-rpath,\$ORIGIN/../lib:\$ORIGIN/../soem_deps/lib"
    )
endforeach()


install(TARGETS ${EXAMPLE_NAME} DESTINATION bin)
install(DIRECTORY ${HAND_CONTROLLER_INCLUDE_DIR}/ DESTINATION include)
