set(COMMON_INC_DIR "${CMAKE_SOURCE_DIR}/common/include")
set(DRIVERS_INC_DIR "${CMAKE_SOURCE_DIR}/src/drivers/include")
set(DDRSIM_INC_DIR ${COMMON_INC_DIR}/sim/ddr)
set(FREERTOS_DIR "${CMAKE_SOURCE_DIR}/third_party/os/freertos")
set(STARTUP_SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/init_hw.c)

if(BARE_METAL)
    list(APPEND STARTUP_SOURCES ${TARGET_CHIP_SOURCES})
    set_property(SOURCE ${TARGET_CHIP_SOURCES} APPEND PROPERTY COMPILE_DEFINITIONS ${EXTRA_FLAGS})
endif()

if(RTOS)
    list(APPEND STARTUP_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/freertos_main.c
        ${CMAKE_CURRENT_SOURCE_DIR}/freertos_pci.c
        ${CMAKE_CURRENT_SOURCE_DIR}/freertos_sim.c
        ${CMAKE_CURRENT_SOURCE_DIR}/freertos_net.c
    )
    if(BARE_METAL)
        # The path to the FreeRTOS port sources is defined by the FREERTOS_PORT variable in port/<arch>/<chip>/CMakeLists.txt
        set(FREERTOS_PORT_DIR "${FREERTOS_DIR}/portable/GCC/${FREERTOS_PORT}")
        set(RTOS_LIBS freertos_lib)
    else()
        set(FREERTOS_PORT_DIR "${FREERTOS_DIR}/portable/ThirdParty/GCC/Posix")
        set(RTOS_LIBS freertos_lib pthread rt)
    endif()
else()
    list(APPEND STARTUP_SOURCES
        ${CMAKE_CURRENT_SOURCE_DIR}/event_loop_main.c
        ${CMAKE_CURRENT_SOURCE_DIR}/event_loop_test.c
    )
endif()

function(add_post_build_bin_extraction TARGET_NAME)
    if(NOT CMAKE_OBJCOPY)
        message(FATAL_ERROR "[CMake] CMAKE_OBJCOPY utility tool is missing from the toolchain configuration layout.")
    endif()
    message(STATUS "[CMake] Registering flat binary post-build extraction hook for: ${TARGET_NAME}")
    add_custom_command(
        TARGET ${TARGET_NAME} POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${TARGET_NAME}> $<TARGET_FILE_DIR:${TARGET_NAME}>/${TARGET_NAME}.bin
        COMMENT "Extracting raw flat flash firmware layout payload: ${TARGET_NAME}.bin"
        VERBATIM
    )
endfunction()

add_executable(runner ${STARTUP_SOURCES})
add_post_build_bin_extraction(runner)

if(BARE_METAL)
    set_target_properties(runner PROPERTIES SUFFIX ".elf")
    target_compile_definitions(runner PRIVATE BARE_METAL)
    if(ENABLE_PCI)
        target_compile_definitions(runner PRIVATE ENABLE_PCI)
    endif()
endif()

if(RTOS)
    target_compile_definitions(runner PRIVATE ENABLE_RTOS)
endif()
if(ENABLE_TARGET_CHIP)
    target_compile_definitions(runner PRIVATE "${ENABLE_TARGET_CHIP}")
endif()
if(ENABLE_SIM)
    target_compile_definitions(runner PRIVATE ENABLE_SIM)
endif()
if(ENABLE_PROF)
    target_compile_definitions(runner PRIVATE ENABLE_PROF)
endif()
if(TEST)
    # From src/testhub, src/drivers/<block name>/tests, common/src/<name>/tests
    set(TESTS_LIBS soc_tests sys_tests)
endif()
if(CLI)
    set(EMBEDDED_CLI_LIB embedded_cli_lib)
endif()
if(RTOS AND ENABLE_NET)
    set(NIMBLE_LIB nimble_lib)
    set(COREMQTT_LIB coremqtt_lib)
    target_compile_definitions(runner PRIVATE ENABLE_NET)
    target_link_options(runner PRIVATE -Wl,--wrap=realloc -Wl,--wrap=malloc -Wl,--wrap=free)
endif()

# Link the SDK components
target_link_libraries(runner PRIVATE
    cli_lib
    infra_lib
    ${RTOS_LIBS}
    ${TESTS_LIBS}
    ${TARGET_CHIP_LIB} # From port/<arch>/<chip>/CMakeLists.txt
    soc_drivers    # From src/drivers
    ${EMBEDDED_CLI_LIB}
    tfa_libc_lib   # TF-A libc
    ${NIMBLE_LIB}
    ${COREMQTT_LIB}
    ${EXTRA_LIBS}
)

target_include_directories(runner PRIVATE
    ${TARGET_CHIP_INC_DIRS} # From port/<arch>/<chip>/CMakeLists.txt
    # FreeRTOS
    ${FREERTOS_DIR}/include
    ${FREERTOS_PORT_DIR}
    ${COMMON_INC_DIR}/os/freertos # freertos config
    # Common / Arch
    ${COMMON_INC_DIR}
    ${COMMON_INC_DIR}/arch
    ${COMMON_INC_DIR}/diagnostic/logging
    # Drivers / Hardware
    ${DDRSIM_INC_DIR}
    ${DRIVERS_INC_DIR}
    ${DRIVERS_INC_DIR}/regs
    # TF-A libc
    $<$<BOOL:${BARE_METAL}>:${COMMON_INC_DIR}/lib/libc>
)

target_compile_options(runner PRIVATE -fno-builtin-printf -fno-builtin-puts -Wall -Wextra ${OFLAGS})
target_link_options(runner PRIVATE "-Wl,-Map=runner.map")
