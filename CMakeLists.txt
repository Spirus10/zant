cmake_minimum_required(VERSION 3.25)

project(zant LANGUAGES C CXX)

enable_testing()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(coff_loader_core
    loader/coff_loader.cpp
)

add_executable(zant
    zant.cpp
    runtime/config.cpp
    runtime/protocol.cpp
    runtime/transport.cpp
    runtime/tasks.cpp
    runtime/runtime.cpp
)

target_compile_definitions(coff_loader_core PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_definitions(zant PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

target_link_libraries(zant PRIVATE coff_loader_core winhttp crypt32 rpcrt4)

foreach(target coff_loader_core zant)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /EHsc /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endforeach()

function(add_coff_fixture name source expected_stdout)
    set(output_dir "${CMAKE_CURRENT_BINARY_DIR}/fixtures")
    set(output_obj "${output_dir}/${name}.obj")
    file(TO_NATIVE_PATH "${output_obj}" output_obj_native)
    file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/${source}" source_native)

    add_custom_command(
        OUTPUT "${output_obj}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${output_dir}"
        COMMAND "${CMAKE_C_COMPILER}" /nologo /c /TC /GS- /Gs2147483647 /guard:cf- /sdl- /Zl /Fo${output_obj_native} "${source_native}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${source}"
        VERBATIM
    )

    add_custom_target("${name}_obj" ALL DEPENDS "${output_obj}")

    add_test(
        NAME "${name}"
        COMMAND
            "${CMAKE_COMMAND}"
            -DLOADER=$<TARGET_FILE:zant>
            -DOBJECT_FILE=${output_obj}
            -DEXPECTED_STDOUT=${expected_stdout}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/RunLoaderTest.cmake"
    )
endfunction()

function(add_coff_payload name source)
    set(output_dir "${CMAKE_CURRENT_BINARY_DIR}/payloads")
    set(output_obj "${output_dir}/${name}.obj")
    file(TO_NATIVE_PATH "${output_obj}" output_obj_native)
    file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/${source}" source_native)

    add_custom_command(
        OUTPUT "${output_obj}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${output_dir}"
        COMMAND "${CMAKE_C_COMPILER}" /nologo /c /TC /GS- /Gs2147483647 /guard:cf- /sdl- /Zl /DZANT_RUNTIME_OUTPUT=1 /Fo${output_obj_native} "${source_native}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${source}"
        VERBATIM
    )

    add_custom_target("payload_${name}_obj" ALL DEPENDS "${output_obj}")
endfunction()

add_coff_fixture(fixture_basic tests/fixtures/basic_return.c "Entry point returned 1337")
add_coff_fixture(fixture_relocation tests/fixtures/relocation_data.c "Entry point returned 42")
add_coff_fixture(fixture_import tests/fixtures/import_kernel32.c "Entry point returned 77")
add_coff_fixture(fixture_whoami tasks/whoami.c "Entry point returned 91")

add_coff_payload(whoami tasks/whoami.c)
add_coff_payload(pwd tasks/pwd.c)
add_coff_payload(ipconfig tasks/ipconfig.c)
add_coff_payload(ps tasks/ps.c)
add_coff_payload(net tasks/net.c)
add_coff_payload(cd tasks/cd.c)
add_coff_payload(download tasks/download.c)
add_coff_payload(execute tasks/execute.c)
add_coff_payload(kill tasks/kill.c)
add_coff_payload(ls tasks/ls.c)
add_coff_payload(upload tasks/upload.c)
