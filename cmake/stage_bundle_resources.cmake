# Linux bundles only (called by CMakeLists.txt after the VST3 target is built, as a POST_BUILD step):
# removes the .txt files a previous configuration left in Contents/Resources, then copies this configuration's
# ENGINE.txt, EDITOR.txt and font licence texts. JUCE's moduleinfo.json (written by an earlier POST_BUILD step) is left
# alone. (Adapted from the RECORDMIXDIE JIVA route.)
#   cmake -D RM_RESOURCES_DIR=<bundle>/Contents/Resources -D "RM_RESOURCE_FILES=<file>;<file>..." -P stage_bundle_resources.cmake
if(NOT RM_RESOURCES_DIR)
    message(FATAL_ERROR "RM_RESOURCES_DIR not set")
endif()
file(MAKE_DIRECTORY "${RM_RESOURCES_DIR}")
file(GLOB rm_stale "${RM_RESOURCES_DIR}/*.txt")
if(rm_stale)
    file(REMOVE ${rm_stale})
endif()
foreach(f IN LISTS RM_RESOURCE_FILES)
    file(COPY "${f}" DESTINATION "${RM_RESOURCES_DIR}")
endforeach()
