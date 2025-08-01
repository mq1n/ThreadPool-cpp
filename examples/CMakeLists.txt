# Examples CMakeLists.txt

# Common settings for all examples
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/examples)

# Function to add an example
function(add_example name)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE threadpool)
    
    # Copy to build directory for easy running
    add_custom_command(TARGET ${name} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        $<TARGET_FILE:${name}>
        ${CMAKE_BINARY_DIR}/${name}${CMAKE_EXECUTABLE_SUFFIX}
    )
endfunction()

# Add examples
add_example(basic_example)
add_example(priority_example)
add_example(batch_processing)

# Optional: Add a custom target to build all examples
add_custom_target(examples
    DEPENDS basic_example priority_example batch_processing
)