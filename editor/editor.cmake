# ROCK-MATE — the editor. Included by CMakeLists.txt after juce_add_plugin(RockMate ...).
# Sets RM_EDITOR_SOURCES / RM_EDITOR_LIBS / RM_EDITOR_BUNDLE_RESOURCES.
#   rm_ui_data: BinaryData with the embedded fonts (resources/fonts): seven static Archivo instances made by
#   tools/make_font_instances.py and IBM Plex Mono Regular (unmodified).
set(RM_EDITOR_DIR ${CMAKE_CURRENT_LIST_DIR})
get_filename_component(RM_REPO_DIR ${CMAKE_CURRENT_LIST_DIR}/.. ABSOLUTE)

file(GLOB RM_EDITOR_SOURCES CONFIGURE_DEPENDS ${RM_EDITOR_DIR}/*.cpp)

file(GLOB RM_UI_FONTS CONFIGURE_DEPENDS ${RM_REPO_DIR}/resources/fonts/*.ttf)
if(NOT TARGET rm_ui_data)
    juce_add_binary_data(rm_ui_data HEADER_NAME "RmUiData.h" NAMESPACE RmUiData SOURCES ${RM_UI_FONTS})
    set_target_properties(rm_ui_data PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()
set(RM_EDITOR_LIBS rm_ui_data)

# SIL OFL: each embedded font family's licence travels with the bundle (Contents/Resources).
set(RM_EDITOR_BUNDLE_RESOURCES
    ${RM_REPO_DIR}/resources/fonts/licences/OFL-archivo.txt
    ${RM_REPO_DIR}/resources/fonts/licences/OFL-ibmplexmono.txt)
