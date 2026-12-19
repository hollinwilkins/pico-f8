# Simulation smoke test from M1: a tiny Calyx design that clears the screen,
# compared with the reference model. Build steps are in cmake/Calyx.cmake.
include(Calyx)
if (NOT PF8_CALYX_OK)
    return()
endif()

set(cls_sv "${CMAKE_CURRENT_BINARY_DIR}/cls.sv")
calyx_to_sv("${cls_sv}" "${CMAKE_CURRENT_SOURCE_DIR}/cls_smoke/cls.py")
verilate_tb(cls_smoke_tb TOP main PREFIX Vcls
    SOURCES "${cls_sv}" "${CMAKE_CURRENT_SOURCE_DIR}/cls_smoke/tb.cpp")

add_executable(cls_smoke_ref cls_smoke/ref.c)
target_link_libraries(cls_smoke_ref PRIVATE pf8_refmodel)

add_test(NAME sim_cls_smoke
    COMMAND "${CMAKE_COMMAND}"
        -DTB=${cls_smoke_tb_EXE} -DREF=$<TARGET_FILE:cls_smoke_ref>
        -DFRAMETOOL=$<TARGET_FILE:pf8frame> -DCOLOUR=12
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cls_smoke
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cls_smoke/compare.cmake")
