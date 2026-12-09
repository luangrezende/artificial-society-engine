add_executable(ase main.cpp repl.cpp commands.cpp genesis_lab.cpp)
target_link_libraries(ase PRIVATE ase_host)
target_compile_options(ase PRIVATE ${ASE_WARNINGS})
