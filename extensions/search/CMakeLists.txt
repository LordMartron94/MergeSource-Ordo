add_library(ordo_search SHARED
    src/os_search.c
)
add_library(Ordo::Search ALIAS ordo_search)

target_include_directories(ordo_search PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(ordo_search
    PRIVATE ${ordo_project_options}
    PUBLIC Ordo::Ordo
)

if(BUILD_TESTING)
    add_executable(ordo_search_tests tests/os_search_tests.c)
    target_link_libraries(ordo_search_tests PRIVATE ${ordo_project_options} Ordo::Search)
    add_test(NAME ordo_search_tests COMMAND ordo_search_tests)
    set_tests_properties(ordo_search_tests PROPERTIES TIMEOUT 120)

    add_executable(ordo_search_parts examples/os_search_parts.c)
    target_link_libraries(ordo_search_parts PRIVATE ${ordo_project_options} Ordo::Search)
    add_test(NAME ordo_search_parts COMMAND ordo_search_parts)
    set_tests_properties(ordo_search_parts PROPERTIES
        PASS_REGULAR_EXPRESSION "speed 145, proven best: every build was tried\nAM5 eight-core\nAM5 board\ndrive C\ndrive D")

    add_executable(ordo_search_team examples/os_search_team.c)
    target_link_libraries(ordo_search_team PRIVATE ${ordo_project_options} Ordo::Search)
    add_test(NAME ordo_search_team COMMAND ordo_search_team)
    set_tests_properties(ordo_search_team PROPERTIES PASS_REGULAR_EXPRESSION "5 teams, each one survives")
endif()
