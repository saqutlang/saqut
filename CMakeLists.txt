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

# Kök dizindeki main.cpp
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp")
    list(APPEND SRC_FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp"
    )
endif()

add_executable(saqut ${SRC_FILES})

# Proje header'ları
target_include_directories(saqut PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

#####################################
# LLVM (şimdilik paylaşımlı: llvm-install-shared; dağıtımda llvm-install ile statik yapılabilir)
#####################################

find_package(LLVM CONFIG REQUIRED
    PATHS "${CMAKE_CURRENT_SOURCE_DIR}/llvm-install-shared/lib/cmake/llvm"
    NO_DEFAULT_PATH
)

message(STATUS "Found LLVM ${LLVM_PACKAGE_VERSION}")

# LLVM RTTI'siz derlendiyse bizim kod da öyle olmalı (typeinfo link hataları)
if(NOT LLVM_ENABLE_RTTI)
    target_compile_options(saqut PRIVATE -fno-rtti)
endif()

target_include_directories(saqut SYSTEM PRIVATE
    ${LLVM_INCLUDE_DIRS}
)

separate_arguments(
    LLVM_DEFINITIONS_LIST
    NATIVE_COMMAND
    ${LLVM_DEFINITIONS}
)

target_compile_definitions(saqut PRIVATE
    ${LLVM_DEFINITIONS_LIST}
)

# native + nativecodegen: JIT için host hedefinin (X86/AArch64) backend'i
llvm_config(saqut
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

#####################################
# Binary boyutunu küçült
#####################################

target_compile_options(saqut PRIVATE
    -ffunction-sections
    -fdata-sections
)

target_link_options(saqut PRIVATE
    -Wl,--gc-sections
)
target_link_options(saqut PRIVATE -Wl,--as-needed)

#####################################
# AddressSanitizer derlemesi:  cmake -B build-asan -DSAQUT_ASAN=ON
# Hem saqut/runtime hem de JIT'in ürettiği kod enstrümante edilir.
#####################################
# AOT için runtime static kütüphanesi (saqut build -> c++ obj libsaqutrt.a)
add_library(saqutrt STATIC "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/rt.cpp")
target_include_directories(saqutrt PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_compile_options(saqutrt PRIVATE -fno-rtti -fPIC)
add_dependencies(saqut saqutrt)
target_compile_definitions(saqut PRIVATE SAQUT_RT_LIB="$<TARGET_FILE:saqutrt>")
# AOT bağlama: derlediğimiz LLVM'in lld'si (docs/BUILD.md). Sistem ld'sine düşülmez.
target_compile_definitions(saqut PRIVATE SAQUT_LLD_DIR="${LLVM_TOOLS_BINARY_DIR}")

option(SAQUT_ASAN "AddressSanitizer ile derle (runtime + JIT kodu)" OFF)
if(SAQUT_ASAN)
    target_compile_options(saqut PRIVATE -fsanitize=address -fno-omit-frame-pointer)
    target_link_options(saqut PRIVATE -fsanitize=address)
    target_compile_definitions(saqut PRIVATE SAQUT_ASAN_BUILD)
else()
    target_link_options(saqut PRIVATE -static-libstdc++ -static-libgcc)
endif()

# Mutasyon taraması için bilerek hata ekleyen anahtarlar (scripts/rcopt_mutation.sh). Üretim ikilisinde KAPALI.
option(SAQUT_MUTATION_TESTS "Mutasyon test anahtarlarını derle (yalnızca CI taraması)" OFF)
if(SAQUT_MUTATION_TESTS)
    target_compile_definitions(saqut PRIVATE SAQUT_MUTATION_TESTS)
endif()
