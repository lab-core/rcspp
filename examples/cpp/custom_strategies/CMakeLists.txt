# The program of the guide's tutorial "Building a strategy from the kernel's parts"
# (docs/advanced/custom-strategies.md): strategies of one's own, on a pricing graph built in code.
# Self-contained, so it is built (and run, as a test) with the library, to keep it compiling.

add_executable(rcspp-custom-strategies
    custom_strategies_main.cpp
    ${CMAKE_SOURCE_DIR}/cpp/rcspp/utils/timer.cpp
)
target_include_directories(rcspp-custom-strategies PRIVATE ${CMAKE_SOURCE_DIR}/cpp)
add_dependencies(rcspp-custom-strategies generate_umbrella_header)  # rcspp.hpp is generated
add_test(NAME custom-strategies-example COMMAND rcspp-custom-strategies)
