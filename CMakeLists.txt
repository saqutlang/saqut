cmake_minimum_required(VERSION 3.16)

project(saqut VERSION 2.0.1 LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Build tipi verilmediyse Release olsun
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

add_compile_definitions(
    SAQUT_VERSION="${PROJECT_VERSION}"
    SAQUT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
)

add_compile_options(
    -Wall
    -Wextra
)

# Find all .cpp files under src/ recursively
file(GLOB_RECURSE SRC_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)
# The runtime: the sources of the AOT library saqutrt (saqut_core has them through the glob above).
# Experiment.cpp is the T-0 experiment's and is not part of an AOT program.
file(GLOB RUNTIME_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/*.cpp")
list(FILTER RUNTIME_SOURCES EXCLUDE REGEX "/Experiment\\.cpp$")
# A runtime function defined outside the list's namespace would not be checked against
# runtime/RuntimeFunctions.def: without a previous declaration it is an error.
set_source_files_properties(${RUNTIME_SOURCES} PROPERTIES COMPILE_OPTIONS -Werror=missing-declarations)

# The HTTP/1.1 parser (DECISIONS.md K-148): third-party C, unchanged, part of the runtime
set(LLHTTP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/llhttp")
set(LLHTTP_SOURCES "${LLHTTP_DIR}/src/api.c" "${LLHTTP_DIR}/src/http.c" "${LLHTTP_DIR}/src/llhttp.c")
set_source_files_properties(${LLHTTP_SOURCES} PROPERTIES COMPILE_OPTIONS -w)

# Frontend (src/frontend/) LLVM'e bağımlı değildir: ayrı statik kütüphane saqutfrontend (aşağıda)
list(FILTER SRC_FILES EXCLUDE REGEX "/src/frontend/")
# The sampler of `bench --profile` belongs to the profiled program only (saqutrt-profile, below)
file(GLOB PROFILE_RUNTIME_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/profile/*.cpp")
list(FILTER SRC_FILES EXCLUDE REGEX "/src/runtime/profile/")
set_source_files_properties(${PROFILE_RUNTIME_SOURCES} PROPERTIES COMPILE_OPTIONS -Werror=missing-declarations)
# The recorder of `saqut lab` belongs to the measured program only (saqutrt-lab, below)
file(GLOB LAB_RUNTIME_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/lab/*.cpp")
list(FILTER SRC_FILES EXCLUDE REGEX "/src/runtime/lab/")
set_source_files_properties(${LAB_RUNTIME_SOURCES} PROPERTIES COMPILE_OPTIONS -Werror=missing-declarations)

# The standard library (std/*.sqt) is embedded in the binary as generated C++ (DECISIONS.md K-55, K-78)
file(GLOB STD_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/std/*.sqt")
set(STD_GENERATED "${CMAKE_CURRENT_BINARY_DIR}/generated/StandardSources.cpp")
add_custom_command(
    OUTPUT "${STD_GENERATED}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
    COMMAND ${CMAKE_COMMAND} "-DSTD_DIR=${CMAKE_CURRENT_SOURCE_DIR}/std" "-DOUT=${STD_GENERATED}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedStandardLibrary.cmake"
    DEPENDS ${STD_SOURCES} "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedStandardLibrary.cmake"
    COMMENT "Embedding std/*.sqt")

# The documentation pages (docs/site) are embedded the same way, for `saqut docs`
file(GLOB DOCS_PAGES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/docs/site/*.md")
set(DOCS_GENERATED "${CMAKE_CURRENT_BINARY_DIR}/generated/DocumentationPages.cpp")
add_custom_command(
    OUTPUT "${DOCS_GENERATED}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
    COMMAND ${CMAKE_COMMAND} "-DDOCS_DIR=${CMAKE_CURRENT_SOURCE_DIR}/docs/site" "-DOUT=${DOCS_GENERATED}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedDocumentation.cmake"
    DEPENDS ${DOCS_PAGES} "${CMAKE_CURRENT_SOURCE_DIR}/docs/site/index.txt"
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedDocumentation.cmake"
    COMMENT "Embedding docs/site")

# The bodiless functions of std/*.sqt (K-129): tools/GenerateForeign.cpp reads the declarations and
# writes the C prototypes the runtime's bodies include and the JIT's symbol table.
add_executable(saqut-ffigen "${CMAKE_CURRENT_SOURCE_DIR}/tools/GenerateForeign.cpp")
target_link_libraries(saqut-ffigen PRIVATE saqutfrontend)
set(FOREIGN_HEADER "${CMAKE_CURRENT_BINARY_DIR}/generated/ForeignPrototypes.h")
set(FOREIGN_TABLE "${CMAKE_CURRENT_BINARY_DIR}/generated/ForeignSymbols.cpp")
add_custom_command(
    OUTPUT "${FOREIGN_HEADER}" "${FOREIGN_TABLE}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/generated"
    COMMAND saqut-ffigen "${CMAKE_CURRENT_BINARY_DIR}/generated" ${STD_SOURCES}
    DEPENDS saqut-ffigen ${STD_SOURCES}
    COMMENT "Generating the foreign prototypes of std/*.sqt")
add_custom_target(saqut-foreign DEPENDS "${FOREIGN_HEADER}" "${FOREIGN_TABLE}")

# Build settings are shared by three targets: saqut_core (the src/ objects), saqut (the CLI) and saqut-builder-tests
add_library(saqut_core OBJECT ${SRC_FILES} ${LLHTTP_SOURCES} "${STD_GENERATED}" "${DOCS_GENERATED}"
            "${FOREIGN_TABLE}")
target_include_directories(saqut_core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_dependencies(saqut_core saqut-foreign)
add_executable(saqut "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp" $<TARGET_OBJECTS:saqut_core>)
# The Builder tests are not visible in the CLI: a separate executable + ctest (docs/ARCHITECTURE.md §6)
file(GLOB BUILDER_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/builder/*.cpp")
add_executable(saqut-builder-tests ${BUILDER_TEST_SOURCES} $<TARGET_OBJECTS:saqut_core>)
# The test suites over tests/ (saqut-tests [all|sqt|hir]); the debug tests start the `saqut` binary
file(GLOB TEST_RUNNER_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/runner/*.cpp")
add_executable(saqut-tests ${TEST_RUNNER_SOURCES} $<TARGET_OBJECTS:saqut_core>)
target_compile_definitions(saqut-tests PRIVATE SAQUT_BINARY="$<TARGET_FILE:saqut>")
add_dependencies(saqut-tests saqut)
# The answers to an editor's questions (src/language/Analysis.h)
file(GLOB LANGUAGE_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/language/*.cpp")
add_executable(saqut-language-tests ${LANGUAGE_TEST_SOURCES} $<TARGET_OBJECTS:saqut_core>)
# The parts of `saqut docs` over made-up pages; tests/docs.sh runs it
file(GLOB DOCS_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/docs/*.cpp")
add_executable(saqut-docs-tests ${DOCS_TEST_SOURCES} $<TARGET_OBJECTS:saqut_core>)
# The two compiler stages used as a library (no CLI)
add_executable(saqut-compiler-tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/compiler/main.cpp" $<TARGET_OBJECTS:saqut_core>)
# The protocol layer of the language server and the message framing
add_executable(saqut-protocol-tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp/protocol/main.cpp" $<TARGET_OBJECTS:saqut_core>)
# The start-up check of `build --cpu` over made-up processors (tests/cpu.sh runs real executables)
add_executable(saqut-cpu-tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/cpu/main.cpp" $<TARGET_OBJECTS:saqut_core>)
# __jit_debug_descriptor of the LLVM library must be read through the GOT: a direct access makes the
# linker copy the variable into our executable, and gdb/lldb would look at the original.
set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/src/debugger/Debuggee.cpp" PROPERTIES COMPILE_OPTIONS -fPIC)
# The debugger engine used directly (src/debugger/Debugger.h); it starts itself as the debuggee
add_executable(saqut-debugger-tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/debugger/main.cpp"
               "${CMAKE_CURRENT_SOURCE_DIR}/tests/debugger/sweep.cpp" $<TARGET_OBJECTS:saqut_core>)
set(SAQUT_COMPILE_TARGETS saqut_core saqut saqut-cpu-tests saqut-builder-tests saqut-compiler-tests saqut-language-tests
    saqut-protocol-tests saqut-debugger-tests saqut-adapter-tests saqut-tests saqut-docs-tests)
set(SAQUT_LINK_TARGETS saqut saqut-cpu-tests saqut-builder-tests saqut-compiler-tests saqut-language-tests
    saqut-protocol-tests saqut-debugger-tests saqut-adapter-tests saqut-tests saqut-docs-tests)
enable_testing()
add_test(NAME builder COMMAND saqut-builder-tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME language COMMAND saqut-language-tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME protocol COMMAND saqut-protocol-tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME compiler COMMAND saqut-compiler-tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(saqut-debugger-tests PRIVATE SAQUT_BINARY="$<TARGET_FILE:saqut>"
                           SAQUT_SOURCE_TESTS="${CMAKE_CURRENT_SOURCE_DIR}/tests")
add_dependencies(saqut-debugger-tests saqut)
add_test(NAME debugger COMMAND saqut-debugger-tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
set_tests_properties(debugger PROPERTIES TIMEOUT 600)
# The debug adapter's order of responses and events, with a fake engine
add_executable(saqut-adapter-tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/dap/main.cpp" $<TARGET_OBJECTS:saqut_core>)
add_test(NAME adapter COMMAND saqut-adapter-tests)
# Parser golden test: digests of the `saqut fmt` output for corrupted .hir variants (scripts/parser_golden.py)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME parser-golden COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_CURRENT_SOURCE_DIR}/scripts/parser_golden.py" $<TARGET_FILE:saqut>)
    # Random operands that leave early: what is computed is printed and nothing leaks
    add_test(NAME early-exit-fuzz COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_CURRENT_SOURCE_DIR}/scripts/early_exit_fuzz.py" $<TARGET_FILE:saqut> 1 200)
    set_tests_properties(early-exit-fuzz PROPERTIES TIMEOUT 600)
    # The language server over its real stdin/stdout (tests/lsp/)
    add_test(NAME lsp COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp/test_lsp.py" $<TARGET_FILE:saqut>)
    set_tests_properties(lsp PROPERTIES TIMEOUT 600)
    if(SAQUT_ASAN OR SAQUT_TSAN) # thousands of requests, each several times slower
        set_tests_properties(lsp PROPERTIES TIMEOUT 2400 ENVIRONMENT SAQUT_TEST_SLOWDOWN=10)
    endif()
    add_test(NAME lsp-auto-import COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp/test_auto_import.py" $<TARGET_FILE:saqut>)
    set_tests_properties(lsp-auto-import PROPERTIES TIMEOUT 600)
    add_test(NAME lsp-signature-help COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp/test_signature_help.py" $<TARGET_FILE:saqut>)
    set_tests_properties(lsp-signature-help PROPERTIES TIMEOUT 600)
    add_test(NAME lsp-extern COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp/test_extern.py" $<TARGET_FILE:saqut>)
    set_tests_properties(lsp-extern PROPERTIES TIMEOUT 600)
    add_test(NAME lsp-references COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp/test_references.py" $<TARGET_FILE:saqut>)
    set_tests_properties(lsp-references PROPERTIES TIMEOUT 600)
    add_test(NAME lsp-hover-body COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp/test_hover_body.py" $<TARGET_FILE:saqut>)
    set_tests_properties(lsp-hover-body PROPERTIES TIMEOUT 600)
    add_test(NAME lsp-typing COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp/test_typing.py" $<TARGET_FILE:saqut>)
    set_tests_properties(lsp-typing PROPERTIES TIMEOUT 600)
    # The editor features, one test file each (tests/lsp/feature_case.py)
    foreach(feature document_highlight type_targets workspace_symbol folding selection_range inlay_hints semantic_tokens range_formatting call_hierarchy document_link hint_actions)
        add_test(NAME lsp-${feature} COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp/test_${feature}.py" $<TARGET_FILE:saqut>)
        set_tests_properties(lsp-${feature} PROPERTIES TIMEOUT 600)
    endforeach()
    add_test(NAME lsp-rename COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/lsp/test_rename.py" $<TARGET_FILE:saqut>)
    set_tests_properties(lsp-rename PROPERTIES TIMEOUT 1200)
    # `saqut fmt` and the editor's "Format Document" (tests/format/)
    add_test(NAME format COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/format/test_format.py" $<TARGET_FILE:saqut>)
    set_tests_properties(format PROPERTIES TIMEOUT 600)
    # `build` and `bench` leave nothing behind when interrupted
    add_test(NAME interrupt COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/interrupt.py" $<TARGET_FILE:saqut>)
    set_tests_properties(interrupt PROPERTIES TIMEOUT 600)
    # The debug adapter over its real stdin/stdout (tests/dap/)
    add_test(NAME dap COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/dap/test_dap.py" $<TARGET_FILE:saqut>)
    set_tests_properties(dap PROPERTIES TIMEOUT 600)
    add_test(NAME dap-protocol COMMAND ${Python3_EXECUTABLE} -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/dap/test_protocol.py" $<TARGET_FILE:saqut>)
    set_tests_properties(dap-protocol PROPERTIES TIMEOUT 600)
endif()


# Project headers
target_include_directories(saqut_core PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${LLHTTP_DIR}/include")
target_include_directories(saqut PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(saqut-builder-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(saqut-compiler-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(saqut-language-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(saqut-docs-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(saqut-protocol-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(saqut-debugger-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(saqut-adapter-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(saqut-cpu-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(saqut-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/tests")
target_include_directories(saqut-builder-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")

#####################################
# LLVM (shared for now: llvm-install-shared; a release can be made static with llvm-install)
#####################################

option(SAQUT_EXPERIMENT "Build the T-0 RC measurement experiment switches" OFF)

find_package(LLVM CONFIG REQUIRED
    PATHS "${CMAKE_CURRENT_SOURCE_DIR}/llvm-install-shared/lib/cmake/llvm"
    NO_DEFAULT_PATH
)

message(STATUS "Found LLVM ${LLVM_PACKAGE_VERSION}")

# If LLVM was built without RTTI our code must be too (typeinfo link errors)
foreach(target IN LISTS SAQUT_COMPILE_TARGETS)
    if(NOT LLVM_ENABLE_RTTI)
        target_compile_options(${target} PRIVATE -fno-rtti)
    endif()
    target_include_directories(${target} SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS})
endforeach()

separate_arguments(
    LLVM_DEFINITIONS_LIST
    NATIVE_COMMAND
    ${LLVM_DEFINITIONS}
)

foreach(target IN LISTS SAQUT_COMPILE_TARGETS)
    target_compile_definitions(${target} PRIVATE ${LLVM_DEFINITIONS_LIST})
endforeach()

# native + nativecodegen: the backend of the host target (X86/AArch64) for the JIT
foreach(target IN LISTS SAQUT_LINK_TARGETS)
llvm_config(${target}
    core
    support
    executionengine
    orcjit
    native
    nativecodegen
    passes
    analysis
    bitreader
    linker
    transformutils
    ipo
    instcombine
    scalaropts
    target
    targetparser
    orcdebugging
    orctargetprocess
    instrumentation
    debuginfodwarf
    debuginfodwarflowlevel
    object
    demangle
)
endforeach()

#####################################
# Reduce the binary size
#####################################

foreach(target IN LISTS SAQUT_COMPILE_TARGETS)
    target_compile_options(${target} PRIVATE -ffunction-sections -fdata-sections)
endforeach()
foreach(target IN LISTS SAQUT_LINK_TARGETS)
    target_link_options(${target} PRIVATE -Wl,--gc-sections -Wl,--as-needed)
endforeach()

#####################################
# AddressSanitizer build:  cmake -B build-asan -DSAQUT_ASAN=ON
# Both saqut/runtime and the code produced by the JIT are instrumented.
#####################################
# The runtime static library for AOT (saqut build -> ld.lld obj libsaqutrt.a, driver/Linker.cpp)
add_library(saqutrt STATIC ${RUNTIME_SOURCES} ${LLHTTP_SOURCES})
target_include_directories(saqutrt PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${LLHTTP_DIR}/include"
                           "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_dependencies(saqutrt saqut-foreign)
# No debug info in the AOT runtime library: its discarded COMDAT functions would leave overlapping ranges at
# address 0 in the linked executable, which `llvm-dwarfdump --verify` rejects in Debug builds.
target_compile_options(saqutrt PRIVATE -fno-rtti -fPIC -g0)
add_dependencies(saqut_core saqutrt)

# The runtime of the program `saqut bench --profile` runs (K-146): the same sources with frame
# pointers, so that a sample leads back to its callers, and the sampler.
add_library(saqutrt-profile STATIC ${RUNTIME_SOURCES} ${PROFILE_RUNTIME_SOURCES} ${LLHTTP_SOURCES})
target_include_directories(saqutrt-profile PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${LLHTTP_DIR}/include"
                           "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_dependencies(saqutrt-profile saqut-foreign)
target_compile_options(saqutrt-profile PRIVATE -fno-rtti -fPIC -g0 -fno-omit-frame-pointer)
add_dependencies(saqut_core saqutrt-profile)

# The runtime of the program `saqut lab` runs (K-179): the same sources with the hooks of the lab,
# and its recorder.
add_library(saqutrt-lab STATIC ${RUNTIME_SOURCES} ${LAB_RUNTIME_SOURCES} ${LLHTTP_SOURCES})
target_include_directories(saqutrt-lab PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src" "${LLHTTP_DIR}/include"
                           "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_dependencies(saqutrt-lab saqut-foreign)
target_compile_definitions(saqutrt-lab PRIVATE SAQUT_LAB)
target_compile_options(saqutrt-lab PRIVATE -fno-rtti -fPIC -g0)
add_dependencies(saqut_core saqutrt-lab)

# AOT linking: the lld of the LLVM we build (docs/BUILD.md). It never falls back to the system ld.
# A build tree remembers where its linker, runtime library and kit are. A package (SAQUT_PACKAGE,
# scripts/package.sh) remembers nothing: everything is beside the binary (driver/Installation.h).
option(SAQUT_PACKAGE "Build for a release package: no path of this machine in the binary" OFF)
if(NOT SAQUT_PACKAGE)
    foreach(target IN LISTS SAQUT_COMPILE_TARGETS)
        target_compile_definitions(${target} PRIVATE
            SAQUT_RT_LIB="$<TARGET_FILE:saqutrt>"
            SAQUT_RT_PROFILE_LIB="$<TARGET_FILE:saqutrt-profile>"
            SAQUT_RT_LAB_LIB="$<TARGET_FILE:saqutrt-lab>"
            SAQUT_LLD_DIR="${LLVM_TOOLS_BINARY_DIR}"
            SAQUT_KIT_DIR="${CMAKE_CURRENT_BINARY_DIR}/kit")
    endforeach()
endif()

option(SAQUT_ASAN "AddressSanitizer ile derle (runtime + JIT kodu)" OFF)
option(SAQUT_TSAN "Build with ThreadSanitizer (runtime + JIT code)" OFF)
option(SAQUT_UBSAN "Build with UndefinedBehaviorSanitizer (the C++ code: compiler and runtime)" OFF)
if(SAQUT_ASAN)
    foreach(target IN LISTS SAQUT_COMPILE_TARGETS)
        target_compile_options(${target} PRIVATE -fsanitize=address -fno-omit-frame-pointer)
        target_compile_definitions(${target} PRIVATE SAQUT_ASAN_BUILD)
    endforeach()
    foreach(target IN LISTS SAQUT_LINK_TARGETS)
        target_link_options(${target} PRIVATE -fsanitize=address)
    endforeach()
elseif(NOT SAQUT_TSAN AND NOT SAQUT_UBSAN)
    foreach(target IN LISTS SAQUT_LINK_TARGETS)
        target_link_options(${target} PRIVATE -static-libstdc++ -static-libgcc)
    endforeach()
endif()

# ThreadSanitizer build:  cmake -B build-tsan -DSAQUT_TSAN=ON  (runtime + JIT code instrumented)
if(SAQUT_TSAN)
    if(SAQUT_ASAN)
        message(FATAL_ERROR "SAQUT_TSAN and SAQUT_ASAN exclude each other")
    endif()
    foreach(target IN LISTS SAQUT_COMPILE_TARGETS)
        target_compile_options(${target} PRIVATE -fsanitize=thread -fno-omit-frame-pointer -g)
        target_compile_definitions(${target} PRIVATE SAQUT_TSAN_BUILD)
    endforeach()
    foreach(target IN LISTS SAQUT_LINK_TARGETS)
        target_link_options(${target} PRIVATE -fsanitize=thread)
    endforeach()
endif()

# UndefinedBehaviorSanitizer build:  cmake -B build-ubsan -DSAQUT_UBSAN=ON  (UBSAN_OPTIONS=log_path=...)
# Only the C++ code: what the JIT emits is LLVM IR, which this sanitizer does not see. `vptr` needs
# the type information that LLVM and the runtime are built without.
if(SAQUT_UBSAN)
    if(SAQUT_ASAN OR SAQUT_TSAN)
        message(FATAL_ERROR "SAQUT_UBSAN is a build of its own")
    endif()
    foreach(target IN LISTS SAQUT_COMPILE_TARGETS)
        target_compile_options(${target} PRIVATE -fsanitize=undefined -fno-sanitize=vptr -fno-omit-frame-pointer -g1)
        target_compile_definitions(${target} PRIVATE SAQUT_UBSAN_BUILD)
    endforeach()
    foreach(target IN LISTS SAQUT_LINK_TARGETS)
        target_link_options(${target} PRIVATE -fsanitize=undefined)
    endforeach()
endif()

if(NOT SAQUT_ASAN AND NOT SAQUT_TSAN)
    include(cmake/CollectKit.cmake)
endif()

if(SAQUT_PACKAGE)
    foreach(target saqutrt saqutrt-profile saqutrt-lab ${SAQUT_COMPILE_TARGETS})
        if(TARGET ${target})
            target_compile_options(${target} PRIVATE
                "-ffile-prefix-map=${CMAKE_CURRENT_BINARY_DIR}=build"
                "-ffile-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}=saqut"
                "-ffile-prefix-map=${LLVM_INCLUDE_DIRS}=llvm")
        endif()
    endforeach()
    # DT_RPATH, not DT_RUNPATH: it also serves the libraries that the bundled libraries need
    set_target_properties(saqut PROPERTIES BUILD_WITH_INSTALL_RPATH TRUE
                          INSTALL_RPATH "$ORIGIN/../lib/saqut")
    target_link_options(saqut PRIVATE -Wl,--disable-new-dtags)
endif()

# Switches that deliberately inject bugs for the mutation sweep (scripts/rcopt_mutation.sh). OFF in the production binary.
option(SAQUT_MUTATION_TESTS "Build the mutation test switches (CI sweep only)" OFF)
if(SAQUT_MUTATION_TESTS)
    foreach(target IN LISTS SAQUT_COMPILE_TARGETS ITEMS saqutrt-profile saqutrt-lab)
        target_compile_definitions(${target} PRIVATE SAQUT_MUTATION_TESTS)
    endforeach()
endif()

# T-0 experiment (RC counters, NORC bump mode): hidden flags --rc-count / --norc=<bytes>; never in the normal binary.
if(SAQUT_EXPERIMENT)
    foreach(target IN LISTS SAQUT_COMPILE_TARGETS)
        target_compile_definitions(${target} PRIVATE SAQUT_EXPERIMENT)
    endforeach()
endif()

#####################################
# Frontend: sözdizimi katmanı (issue #311). LLVM'e bağlanmaz; `saqut` ikilisine girmez.
# saqutfrontend statik kütüphane, frontendtest ayrı yürütülebilir dosya + ctest (`frontend`).
#####################################
file(GLOB_RECURSE FRONTEND_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/frontend/*.cpp")
file(GLOB FRONTEND_TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tests/frontend/*.cpp")
add_library(saqutfrontend STATIC ${FRONTEND_SOURCES})
target_include_directories(saqutfrontend PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src")
add_executable(frontendtest ${FRONTEND_TEST_SOURCES})
target_link_libraries(frontendtest PRIVATE saqutfrontend)
add_test(NAME frontend COMMAND frontendtest WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
foreach(target saqutfrontend frontendtest)
    if(SAQUT_ASAN)
        target_compile_options(${target} PRIVATE -fsanitize=address -fno-omit-frame-pointer)
    endif()
    if(SAQUT_MUTATION_TESTS)
        target_compile_definitions(${target} PRIVATE SAQUT_MUTATION_TESTS)
    endif()
endforeach()
if(SAQUT_ASAN) # the generator links the instrumented frontend
    target_link_options(saqut-ffigen PRIVATE -fsanitize=address)
endif()
if(SAQUT_ASAN)
    target_link_options(frontendtest PRIVATE -fsanitize=address)
endif()

if(SAQUT_PACKAGE)
    foreach(target saqutfrontend saqut-ffigen)
        target_compile_options(${target} PRIVATE
            "-ffile-prefix-map=${CMAKE_CURRENT_BINARY_DIR}=build"
            "-ffile-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}=saqut")
    endforeach()
endif()

# The compiler (src/compiler, src/driver) uses the frontend library; the CLI and the Builder tests link it.
target_link_libraries(saqut PRIVATE saqutfrontend)
target_link_libraries(saqut-builder-tests PRIVATE saqutfrontend)
target_link_libraries(saqut-compiler-tests PRIVATE saqutfrontend)
target_link_libraries(saqut-language-tests PRIVATE saqutfrontend)
target_link_libraries(saqut-protocol-tests PRIVATE saqutfrontend)
target_link_libraries(saqut-debugger-tests PRIVATE saqutfrontend)
target_link_libraries(saqut-adapter-tests PRIVATE saqutfrontend)
target_link_libraries(saqut-cpu-tests PRIVATE saqutfrontend)
add_test(NAME cpu-features COMMAND saqut-cpu-tests)
# `build --cpu` executables on QEMU's processors; 77: no QEMU, the other processors are not tested
add_test(NAME cpu COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/cpu.sh" $<TARGET_FILE:saqut>)
set_tests_properties(cpu PROPERTIES TIMEOUT 900 SKIP_RETURN_CODE 77)
target_link_libraries(saqut-tests PRIVATE saqutfrontend)
# the parser of `http` on its own: no socket, every cut of every sample, random corruption
add_test(NAME http-parser COMMAND saqut-tests http)
# the programs of tests/sqt and tests/hir; ci.yml runs them in a step of its own
foreach(part 1 2 3 4)
    add_test(NAME sqt-${part} COMMAND saqut-tests sqt/${part}/4)
    set_tests_properties(sqt-${part} PROPERTIES TIMEOUT 900)
endforeach()
add_test(NAME hir COMMAND saqut-tests hir)
set_tests_properties(hir PROPERTIES TIMEOUT 900)
target_link_libraries(saqut-docs-tests PRIVATE saqutfrontend)
add_test(NAME sqt-cli COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/sqt_cli.sh" $<TARGET_FILE:saqut>)
add_test(NAME std-bodies COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/std_bodies.sh" $<TARGET_FILE:saqut>)
# the command line: commands, error paths, exit codes
add_test(NAME cli COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli.sh" $<TARGET_FILE:saqut>)
# `check`: its warnings and LLVM's notes about loops; `lint`: the look of the code
add_test(NAME check COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/check.sh" $<TARGET_FILE:saqut>)
add_test(NAME lint COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/lint.sh" $<TARGET_FILE:saqut>)
# `extern` blocks against libraries of our own: the whole probe, and a copy that lacks functions
foreach(copy IN ITEMS full partial)
    set(source probe.c)
    if(copy STREQUAL "partial")
        set(source partial.c)
    endif()
    add_library(saqutprobe-${copy} SHARED "${CMAKE_CURRENT_SOURCE_DIR}/tests/ffi/${source}")
    set_target_properties(saqutprobe-${copy} PROPERTIES OUTPUT_NAME saqutprobe
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/ffi/${copy}")
    add_dependencies(saqut-tests saqutprobe-${copy})
endforeach()
add_test(NAME ffi COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/ffi.sh" $<TARGET_FILE:saqut>
         "${CMAKE_CURRENT_BINARY_DIR}/ffi")
# the std modules over C libraries (tests/std_c.sh); 77 when none of their C libraries is installed
add_test(NAME std-c COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/std_c.sh"
         $<TARGET_FILE:saqut>)
set_tests_properties(std-c PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
# `saqut lab` (K-179): counting, the call tree, waiting and the report
add_test(NAME lab COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/lab.sh" $<TARGET_FILE:saqut>)
set_tests_properties(lab PROPERTIES TIMEOUT 600)
# `saqut docs`: tests/docs.sh runs the command and saqut-docs-tests (its parts over made-up pages)
add_test(NAME docs COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/docs.sh" $<TARGET_FILE:saqut>)
# every tests/sqt program built ahead of time behaves as under `run`
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    # a sanitizer build is many times slower: the representative subset is enough there
    set(AOT_SUBSET "")
    if(SAQUT_ASAN OR SAQUT_TSAN)
        set(AOT_SUBSET "--subset")
    endif()
    add_test(NAME aot COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/aot_compare.py" $<TARGET_FILE:saqut> ${AOT_SUBSET})
    set_tests_properties(aot PROPERTIES TIMEOUT 900)
    # what of `net` is seen from outside: the `--debug` line, no free descriptor, eight workers
    add_test(NAME net COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/net.py" $<TARGET_FILE:saqut>)
    set_tests_properties(net PROPERTIES TIMEOUT 600)
    # `http` against raw sockets: smuggling, times, limits, leaks, under run and ahead of time
    add_test(NAME http COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/http.py" $<TARGET_FILE:saqut>)
    set_tests_properties(http PROPERTIES TIMEOUT 600)
    # HTTPS of the client against TLS servers on 127.0.0.1; 77 without libssl or the openssl command
    add_test(NAME https COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/https.py" $<TARGET_FILE:saqut>)
    set_tests_properties(https PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    # the HTTPS server, driven by Python's ssl; the same skip
    add_test(NAME https-server COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/https_server.py" $<TARGET_FILE:saqut>)
    set_tests_properties(https-server PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    # raw mode and the terminal size over a pseudo-terminal, under run and ahead of time
    add_test(NAME terminal COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_CURRENT_SOURCE_DIR}/tests/terminal.py" $<TARGET_FILE:saqut>)
    set_tests_properties(terminal PROPERTIES TIMEOUT 600)
    # the terminal screen (tools/tui) with this compiler; it measures how idle the screen is, which
    # a sanitizer build is too slow for
    if(NOT SAQUT_ASAN AND NOT SAQUT_TSAN)
        add_test(NAME tui COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/tui.sh" $<TARGET_FILE:saqut>)
        set_tests_properties(tui PROPERTIES TIMEOUT 600 RUN_SERIAL TRUE)
    endif()
endif()
# `std/stdin.sqt` over real descriptors
add_test(NAME stdin COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/stdin.sh" $<TARGET_FILE:saqut>)
# what of `process` is seen from outside: a child that outlives the program, its signals
add_test(NAME process COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/process.sh" $<TARGET_FILE:saqut>)
# `bench --profile`: programs that spend their time in a known place, and programs that try to
# break the sampler
add_test(NAME profile COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/profile.sh" $<TARGET_FILE:saqut>)
set_tests_properties(profile PROPERTIES TIMEOUT 900)
# `ir --why`, `run --perf`, `build --trace`: what they show, and that they change no code
add_test(NAME llvm_tools COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/llvm_tools.sh" $<TARGET_FILE:saqut>)
