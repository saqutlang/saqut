# The linking kit of `saqut build` (src/driver/Linker.cpp): the start files and static libraries of
# the compiler that builds saqut, copied to <build>/kit. The list is the one the linker names.
set(SAQUT_KIT_FILES Scrt1.o crti.o crtbeginS.o libstdc++.a libgcc.a libgcc_eh.a crtendS.o crtn.o
    libc_nonshared.a)
foreach(file IN LISTS SAQUT_KIT_FILES)
    execute_process(COMMAND "${CMAKE_CXX_COMPILER}" -print-file-name=${file}
                    OUTPUT_VARIABLE found OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(NOT IS_ABSOLUTE "${found}" OR NOT EXISTS "${found}")
        message(FATAL_ERROR "${file} of the linking kit is not installed (${CMAKE_CXX_COMPILER})")
    endif()
    get_filename_component(found "${found}" REALPATH)
    configure_file("${found}" "${CMAKE_CURRENT_BINARY_DIR}/kit/${file}" COPYONLY)
endforeach()
