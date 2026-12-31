cmake_minimum_required(VERSION 3.16)
project(kettle VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(KETTLE_BUILD_EXAMPLES "Build kettle example programs" OFF)
option(KETTLE_BUILD_TESTS "Build kettle unit tests" OFF)

set(KETTLE_CORE_SOURCES
    src/kettle/canvas.c
    src/kettle/color.c
    src/kettle/theme.c
    src/kettle/draw.c
    src/kettle/effects.c
    src/kettle/markdown.c
    src/kettle/code.c
    src/kettle/layout.c
    src/kettle/plot.c
    src/kettle/graph.c
    src/kettle/present.c
    src/kettle/workspace.c
    src/kettle/unicode.c
    src/kettle/output.c
    src/kettle/input.c
    src/kettle/keymap.c
    src/kettle/tree.c
    src/kettle/terminal_screen.c
    src/kettle/terminal_csi.c
    src/kettle/terminal_sgr.c
    src/kettle/terminal_parser.c
)

set(KETTLE_POSIX_SOURCES
    src/kettle/program.c
    src/kettle/program_frame.c
    src/kettle/program_child.c
    src/kettle/program_posix.c
    src/kettle/testing.c
    src/kettle/pty_posix.c
    src/kettle/terminal_posix.c
)

set(KETTLE_COMPONENT_SOURCES
    src/kettle/component.c
    src/kettle/fuzzy.c
    src/kettle/help.c
    src/kettle/textinput.c
    src/kettle/textarea.c
    src/kettle/list.c
    src/kettle/table.c
    src/kettle/viewport.c
    src/kettle/confirm.c
    src/kettle/form.c
    src/kettle/modal.c
    src/kettle/tabs.c
    src/kettle/spinner.c
    src/kettle/toast.c
    src/kettle/palette.c
    src/kettle/motion.c
    src/kettle/treeview.c
    src/kettle/diff.c
    src/kettle/hexview.c
    src/kettle/statusbar.c
    src/kettle/kv.c
)

set(KETTLE_PUBLIC_HEADERS
    src/kettle/components.h
    src/kettle/effects.h
    src/kettle/input.h
    src/kettle/kettle.h
    src/kettle/keymap.h
    src/kettle/layout.h
    src/kettle/markdown.h
    src/kettle/posix.h
    src/kettle/program.h
    src/kettle/pty_posix.h
    src/kettle/style.h
    src/kettle/terminal.h
    src/kettle/testing.h
    src/kettle/tree.h
    src/kettle/workspace.h
)

add_library(kettle_core ${KETTLE_CORE_SOURCES})
add_library(kettle::core ALIAS kettle_core)
target_include_directories(kettle_core PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src/kettle>
    $<INSTALL_INTERFACE:include>
)
target_compile_options(kettle_core PRIVATE -Wall -Wextra -Wpedantic)

add_library(kettle ${KETTLE_CORE_SOURCES} ${KETTLE_POSIX_SOURCES} ${KETTLE_COMPONENT_SOURCES})
add_library(kettle::kettle ALIAS kettle)
target_include_directories(kettle PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src/kettle>
    $<INSTALL_INTERFACE:include>
)
target_compile_options(kettle PRIVATE -Wall -Wextra -Wpedantic)

include(GNUInstallDirs)
install(TARGETS kettle_core kettle EXPORT kettleTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(FILES ${KETTLE_PUBLIC_HEADERS} DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/kettle)
install(FILES LICENSE src/kettle/UNICODE-LICENSE.txt DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/kettle)

if(KETTLE_BUILD_EXAMPLES)
    add_executable(kettle-example examples/kettle.c)
    target_link_libraries(kettle-example PRIVATE kettle::core)

    add_executable(kettle-workspace examples/workspace.c examples/workspace_view.c examples/workspace_input.c)
    target_link_libraries(kettle-workspace PRIVATE kettle::kettle)

    foreach(example counter brew themes components gallery sysmon logview gitview hexview)
        add_executable(kettle-${example} examples/${example}.c)
        target_link_libraries(kettle-${example} PRIVATE kettle::kettle)
    endforeach()
endif()

if(KETTLE_BUILD_TESTS)
    enable_testing()
    file(GLOB KETTLE_TEST_SOURCES CONFIGURE_DEPENDS "tests/c/test_kettle*.c")
    foreach(test_src ${KETTLE_TEST_SOURCES})
        get_filename_component(test_name ${test_src} NAME_WE)
        if(NOT test_name STREQUAL "test_kettle_check")
            add_executable(${test_name} ${test_src})
            target_link_libraries(${test_name} PRIVATE kettle::kettle)
            add_test(NAME ${test_name} COMMAND ${test_name})
        endif()
    endforeach()
    foreach(example counter brew themes components gallery sysmon logview gitview hexview)
        add_executable(test-example-${example} examples/${example}_test.c)
        target_link_libraries(test-example-${example} PRIVATE kettle::kettle)
        add_test(NAME test-example-${example} COMMAND test-example-${example})
    endforeach()
endif()
