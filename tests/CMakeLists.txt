add_executable(ase_tests
  unit/test_core.cpp
  unit/test_memory_social.cpp
  unit/test_actions.cpp
  unit/test_buildings.cpp
  unit/test_observation.cpp
  unit/test_inference.cpp
  unit/test_native_inference.cpp
  unit/test_motivation.cpp
  unit/test_brain.cpp
  unit/test_psyche.cpp
  simulation/test_simulation.cpp
  simulation/test_persistence.cpp
  simulation/test_host.cpp
  simulation/test_weather.cpp
  simulation/test_demography.cpp
  simulation/test_mind.cpp
  simulation/test_observatory.cpp
  simulation/test_modern.cpp
  simulation/test_panorama.cpp
  simulation/test_health_faith.cpp
  simulation/test_village_reality.cpp
  simulation/test_materials.cpp
  simulation/test_establishments.cpp
  simulation/test_macro.cpp
  simulation/test_economy.cpp
  simulation/test_regime.cpp
  simulation/test_housing.cpp
  simulation/test_commerce.cpp
  unit/test_genesis.cpp
  unit/test_genesis_host.cpp
)
target_compile_definitions(ase_tests PRIVATE ASE_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
target_link_libraries(ase_tests PRIVATE ase_host ase_engine ase_sqlite3 GTest::gtest_main)
target_include_directories(ase_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(ase_tests PRIVATE ${ASE_WARNINGS})
include(GoogleTest)
gtest_discover_tests(ase_tests DISCOVERY_TIMEOUT 60)
