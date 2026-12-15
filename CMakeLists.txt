cmake_minimum_required(VERSION 3.16)

project(saqut VERSION 2.0.0 LANGUAGES CXX C)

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

# src/ altındaki tüm .cpp dosyalarını recursive olarak bul
file(GLOB_RECURSE SRC_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

# Derleme ayarları üç hedefte ortaktır: saqut_core (src/ nesneleri), saqut (CLI) ve saqut-builder-tests
add_library(saqut_core OBJECT ${SRC_FILES})
add_executable(saqut "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp" $<TARGET_OBJECTS:saqut_core>)
# Builder testleri CLI'da görünmez: ayrı yürütülebilir dosya + ctest (docs/ARCHITECTURE.md §6)
add_executable(saqut-builder-tests "${CMAKE_CURRENT_SOURCE_DIR}/tests/builder/main.cpp" $<TARGET_OBJECTS:saqut_core>)
set(SAQUT_COMPILE_TARGETS saqut_core saqut saqut-builder-tests)
set(SAQUT_LINK_TARGETS saqut saqut-builder-tests)
enable_testing()
add_test(NAME builder COMMAND saqut-builder-tests WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
# Ayrıştırıcı altın testi: bozulmuş .hir varyantlarının `saqut fmt` çıktı özetleri (scripts/parser_golden.py)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME parser-golden COMMAND ${Python3_EXECUTABLE} -I "${CMAKE_CURRENT_SOURCE_DIR}/scripts/parser_golden.py" $<TARGET_FILE:saqut>)
endif()


# Proje header'ları
target_include_directories(saqut_core PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(saqut PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_include_directories(saqut-builder-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

#####################################
# LLVM (şimdilik paylaşımlı: llvm-install-shared; dağıtımda llvm-install ile statik yapılabilir)
#####################################

find_package(LLVM CONFIG REQUIRED
    PATHS "${CMAKE_CURRENT_SOURCE_DIR}/llvm-install-shared/lib/cmake/llvm"
    NO_DEFAULT_PATH
)

message(STATUS "Found LLVM ${LLVM_PACKAGE_VERSION}")

# LLVM RTTI'siz derlendiyse bizim kod da öyle olmalı (typeinfo link hataları)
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

# native + nativecodegen: JIT için host hedefinin (X86/AArch64) backend'i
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
    transformutils
    target
    targetparser
    orcdebugging
    orctargetprocess
    instrumentation
)
endforeach()

#####################################
# Binary boyutunu küçült
#####################################

foreach(target IN LISTS SAQUT_COMPILE_TARGETS)
    target_compile_options(${target} PRIVATE -ffunction-sections -fdata-sections)
endforeach()
foreach(target IN LISTS SAQUT_LINK_TARGETS)
    target_link_options(${target} PRIVATE -Wl,--gc-sections -Wl,--as-needed)
endforeach()

#####################################
# AddressSanitizer derlemesi:  cmake -B build-asan -DSAQUT_ASAN=ON
# Hem saqut/runtime hem de JIT'in ürettiği kod enstrümante edilir.
#####################################
# AOT için runtime static kütüphanesi (saqut build -> c++ obj libsaqutrt.a)
add_library(saqutrt STATIC "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/rt.cpp")
target_include_directories(saqutrt PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_options(saqutrt PRIVATE -fno-rtti -fPIC)
add_dependencies(saqut_core saqutrt)

# AOT bağlama: derlediğimiz LLVM'in lld'si (docs/BUILD.md). Sistem ld'sine düşülmez.
foreach(target IN LISTS SAQUT_COMPILE_TARGETS)
    target_compile_definitions(${target} PRIVATE
        SAQUT_RT_LIB="$<TARGET_FILE:saqutrt>"
        SAQUT_LLD_DIR="${LLVM_TOOLS_BINARY_DIR}")
endforeach()

option(SAQUT_ASAN "AddressSanitizer ile derle (runtime + JIT kodu)" OFF)
if(SAQUT_ASAN)
    foreach(target IN LISTS SAQUT_COMPILE_TARGETS)
        target_compile_options(${target} PRIVATE -fsanitize=address -fno-omit-frame-pointer)
        target_compile_definitions(${target} PRIVATE SAQUT_ASAN_BUILD)
    endforeach()
    foreach(target IN LISTS SAQUT_LINK_TARGETS)
        target_link_options(${target} PRIVATE -fsanitize=address)
    endforeach()
else()
    foreach(target IN LISTS SAQUT_LINK_TARGETS)
        target_link_options(${target} PRIVATE -static-libstdc++ -static-libgcc)
    endforeach()
endif()

# Mutasyon taraması için bilerek hata ekleyen anahtarlar (scripts/rcopt_mutation.sh). Üretim ikilisinde KAPALI.
option(SAQUT_MUTATION_TESTS "Mutasyon test anahtarlarını derle (yalnızca CI taraması)" OFF)
if(SAQUT_MUTATION_TESTS)
    foreach(target IN LISTS SAQUT_COMPILE_TARGETS)
        target_compile_definitions(${target} PRIVATE SAQUT_MUTATION_TESTS)
    endforeach()
endif()
