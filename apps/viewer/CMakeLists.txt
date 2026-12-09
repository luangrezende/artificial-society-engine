find_package(OpenGL REQUIRED)

add_library(ase_imgui STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(ase_imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(ase_imgui PUBLIC glfw OpenGL::GL)

add_executable(ase-viewer main.cpp viewer.cpp genesis_viewer.cpp genesis_scene.cpp settings.cpp population.cpp inspector.cpp society.cpp panorama.cpp timeline.cpp mind_panel.cpp diorama.cpp scene3d.cpp houses.cpp trees.cpp gl3.cpp)
target_link_libraries(ase-viewer PRIVATE ase_host ase_imgui)
target_compile_options(ase-viewer PRIVATE ${ASE_WARNINGS})
if(MSVC)
  set_target_properties(ase-viewer PROPERTIES WIN32_EXECUTABLE ON)
  target_link_options(ase-viewer PRIVATE /ENTRY:mainCRTStartup)
endif()
target_include_directories(ase-viewer PRIVATE ${PROJECT_SOURCE_DIR}/apps/common)

# The 3D map reads Kenney models baked into one vertex-coloured pack; without Python the viewer keeps the flat map.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  file(GLOB_RECURSE ASE_KENNEY_FILES CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/assets/kenney/*.glb ${PROJECT_SOURCE_DIR}/assets/kenney/*.png)
  set(ASE_MODEL_PACK ${CMAKE_CURRENT_BINARY_DIR}/models.bin)
  add_custom_command(OUTPUT ${ASE_MODEL_PACK}
    COMMAND Python3::Interpreter -I ${PROJECT_SOURCE_DIR}/tools/bake_models.py --assets ${PROJECT_SOURCE_DIR}/assets/kenney --out ${ASE_MODEL_PACK}
    DEPENDS ${PROJECT_SOURCE_DIR}/tools/bake_models.py ${ASE_KENNEY_FILES}
    COMMENT "Baking low-poly models for the 3D map"
    VERBATIM)
  add_custom_target(ase-viewer-models DEPENDS ${ASE_MODEL_PACK})
  add_dependencies(ase-viewer ase-viewer-models)
else()
  message(WARNING "Python 3 not found: the viewer will use the flat map")
endif()
