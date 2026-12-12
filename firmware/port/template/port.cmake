# port.cmake — after the target `pda` exists: the port's files and the SDK's libraries.
target_sources(pda PRIVATE ${CMAKE_CURRENT_LIST_DIR}/main.c ${CMAKE_CURRENT_LIST_DIR}/port.c)
# TODO: target_link_libraries(pda PRIVATE ...), the linker script, the file to flash.
