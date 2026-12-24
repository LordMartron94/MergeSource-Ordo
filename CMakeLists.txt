set(ordo_project_options)
if(TARGET MergeSource::Options)
    set(ordo_project_options MergeSource::Options)
endif()

add_library(ordo SHARED
    src/o_adjacency.c
    src/o_conflict.c
    src/o_graph.c
    src/o_level.c
    src/o_node.c
    src/o_order.c
    src/o_problem.c
    src/o_ready.c
    src/o_reach.c
    src/o_search.c
    src/o_selection.c
    src/o_solution.c
    src/o_successor.c
)
add_library(Ordo::Ordo ALIAS ordo)

target_include_directories(ordo PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(ordo
    PRIVATE ${ordo_project_options}
    PUBLIC Nexus::Nexus
)

if(BUILD_TESTING)
    add_executable(ordo_order_tests tests/o_order_tests.c)
    target_link_libraries(ordo_order_tests PRIVATE ${ordo_project_options} Ordo::Ordo)
    add_test(NAME ordo_order_tests COMMAND ordo_order_tests)
    set_tests_properties(ordo_order_tests PROPERTIES TIMEOUT 120)

    add_executable(ordo_load_order_example examples/o_load_order.c)
    target_link_libraries(ordo_load_order_example PRIVATE ${ordo_project_options} Ordo::Ordo)
    add_test(NAME ordo_load_order_example COMMAND ordo_load_order_example)
    set_tests_properties(ordo_load_order_example PROPERTIES PASS_REGULAR_EXPRESSION "storage\ncharts\nledger")

    add_executable(ordo_solution_tests tests/o_solution_tests.c)
    target_link_libraries(ordo_solution_tests PRIVATE ${ordo_project_options} Ordo::Ordo)
    add_test(NAME ordo_solution_tests COMMAND ordo_solution_tests)
    set_tests_properties(ordo_solution_tests PROPERTIES TIMEOUT 300)

    add_executable(ordo_selection_tests tests/o_selection_tests.c)
    target_link_libraries(ordo_selection_tests PRIVATE ${ordo_project_options} Ordo::Ordo)
    add_test(NAME ordo_selection_tests COMMAND ordo_selection_tests)
    set_tests_properties(ordo_selection_tests PROPERTIES TIMEOUT 120)
endif()

add_subdirectory(extensions/search)
