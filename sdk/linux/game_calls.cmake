# From the executable's objects: the recompiled functions it calls, as stubs through pointers that cpu/dispatch.cpp fills,
# and those it overrides, as the list the game code library is linked with.
cmake_policy(VERSION 3.25)
file(STRINGS ${EXPORTS} lines REGEX "^    __imp__")
foreach(line ${lines})
    string(REGEX REPLACE "^    __imp__" "" name "${line}")
    set(is_game_${name} 1)
endforeach()
execute_process(COMMAND ${NM} -g @${OBJECTS} OUTPUT_VARIABLE symbols COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCHALL " [TU] [A-Za-z_][A-Za-z0-9_]*\n" symbols "${symbols}")
set(calls)
set(own)
foreach(symbol ${symbols})
    string(SUBSTRING "${symbol}" 1 1 kind)
    string(SUBSTRING "${symbol}" 3 -1 name)
    string(STRIP "${name}" name)
    string(REGEX REPLACE "^__imp__" "" base "${name}")
    if(NOT is_game_${base})
        continue()
    endif()
    if(kind STREQUAL "T")
        list(APPEND own ${name})
    else()
        list(APPEND calls ${name})
    endif()
endforeach()
list(REMOVE_DUPLICATES own)
list(REMOVE_DUPLICATES calls)
if(own)
    list(REMOVE_ITEM calls ${own})
endif()
set(names "")
set(strings "")
set(stubs "")
set(n 0)
foreach(name ${calls})
    string(REGEX REPLACE "^__imp__" "" base "${name}")
    string(APPEND names "    .quad .Lname${n}\n")
    string(APPEND strings ".Lname${n}: .asciz \"__imp__${base}\"\n")
    math(EXPR at "${n} * 8")
    string(APPEND stubs "    .globl ${name}\n    .hidden ${name}\n    .type ${name}, @function\n${name}:\n    jmp *x86_game_calls+${at}(%rip)\n")
    math(EXPR n "${n} + 1")
endforeach()
math(EXPR size "${n} * 8 + 8")
file(WRITE ${CALLS} "    .text
${stubs}
    .section .data.rel.ro,\"aw\"
    .balign 8
    .globl x86_game_call_names
    .hidden x86_game_call_names
x86_game_call_names:
${names}    .quad 0
    .section .rodata
${strings}
    .bss
    .balign 8
    .globl x86_game_calls
    .hidden x86_game_calls
x86_game_calls:
    .zero ${size}
    .section .note.GNU-stack,\"\",@progbits
")
set(text "{\n")
foreach(name ${own})
    string(APPEND text "  ${name};\n")
endforeach()
file(WRITE ${OVERRIDES} "${text}};\n")
list(LENGTH own overrides)
message(STATUS "game code: ${n} functions called, ${overrides} overridden")
