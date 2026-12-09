add_library(ase_engine STATIC
  core/config.cpp
  world/world.cpp
  world/weather.cpp
  world/buildings.cpp
  world/spatial.cpp
  world/settlements.cpp
  population/population.cpp
  motivation/motivation.cpp
  brain/genome.cpp
  brain/network.cpp
  brain/policy.cpp
  brain/mind.cpp
  psyche/models.cpp
  psyche/psyche.cpp
  psyche/reflection.cpp
  psyche/persist.cpp
  psyche/report.cpp
  memory/memory.cpp
  social/social.cpp
  actions/actions.cpp
  cognition/observation.cpp
  cognition/utility_policy.cpp
  cognition/cognition.cpp
  inference/http_backend.cpp
  inference/mock_backend.cpp
  inference/native_backend.cpp
  inference/native_text.cpp
  inference/recorded_backend.cpp
  inference/scheduler.cpp
  telemetry/metrics.cpp
  persistence/snapshot.cpp
  persistence/event_log.cpp
  simulation/simulation.cpp
  simulation/inspect.cpp
  simulation/demography.cpp
  simulation/observatory.cpp
  simulation/panorama.cpp
  modern/modern.cpp
  modern/materials.cpp
  modern/establishments.cpp
  modern/housing.cpp
  modern/migration.cpp
  modern/prices.cpp
  modern/informal.cpp
  modern/productivity.cpp
  modern/corruption.cpp
  modern/commerce.cpp
  modern/regime.cpp
  genesis/matter.cpp
  genesis/nature.cpp
  genesis/structure.cpp
  genesis/mind.cpp
  genesis/lab.cpp
  genesis/acts.cpp
  genesis/policy.cpp
  genesis/persist.cpp
)

target_include_directories(ase_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/include)
target_include_directories(ase_engine SYSTEM PRIVATE ${PROJECT_SOURCE_DIR}/third_party/llama-api)
target_link_libraries(ase_engine PUBLIC nlohmann_json::nlohmann_json PRIVATE httplib::httplib ase_sqlite3)
target_compile_options(ase_engine PRIVATE ${ASE_WARNINGS})
target_compile_definitions(ase_engine PUBLIC ASE_VERSION="${PROJECT_VERSION}" ASE_GIT_HASH="${ASE_GIT_HASH}")
if(WIN32)
  target_compile_definitions(ase_engine PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00)
  target_link_libraries(ase_engine PRIVATE psapi ws2_32 advapi32)
else()
  target_link_libraries(ase_engine PRIVATE ${CMAKE_DL_LIBS} pthread)
endif()

# Front-end boundary (REPL, viewer); PIC so it can link into a shared library.
add_library(ase_host STATIC host/host.cpp host/population_query.cpp host/mind_detail.cpp host/genesis_host.cpp)
target_link_libraries(ase_host PUBLIC ase_engine)
target_compile_options(ase_host PRIVATE ${ASE_WARNINGS})
set_target_properties(ase_engine ase_host PROPERTIES POSITION_INDEPENDENT_CODE ON)

if(ASE_SANITIZE)
  if(MSVC)
    target_compile_options(ase_engine PUBLIC /fsanitize=address)
  else()
    target_compile_options(ase_engine PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(ase_engine PUBLIC -fsanitize=address,undefined)
  endif()
endif()
