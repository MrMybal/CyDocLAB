set(CYDOCLAB_CYUI_SOURCE_DIR "" CACHE PATH "Path to the CyUI source checkout")
if(NOT EXISTS "${CYDOCLAB_CYUI_SOURCE_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "Set CYDOCLAB_CYUI_SOURCE_DIR to the CyUI checkout.")
endif()
if(NOT TARGET CyUI::Core)
    set(CYUI_BUILD_DEMO OFF)
    set(CYUI_BUILD_AUDIO OFF)
    set(CYUI_BUILD_GALLERY OFF)
    add_subdirectory("${CYDOCLAB_CYUI_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/cyui")
endif()
if(NOT TARGET CyDocLab::ui)
    add_subdirectory("${PROJECT_SOURCE_DIR}/ui" "${CMAKE_CURRENT_BINARY_DIR}/doclab-ui")
endif()

find_package(SDL3 3.2 CONFIG REQUIRED)
set(backends "${CYDOCLAB_CYUI_SOURCE_DIR}/third_party/imgui-sdl3")
add_library(cydoclab_desktop SHARED native/analysis.cpp native/compare.cpp native/desktop.cpp native/findings.cpp
    native/report.cpp native/translations.cpp native/views.cpp native/workspace.cpp
    "${backends}/imgui_impl_sdl3.cpp" "${backends}/imgui_impl_sdlrenderer3.cpp")
# stb_image_write encodes the page images of the exported report.
target_include_directories(cydoclab_desktop PRIVATE "${backends}" "${CYDOCLAB_CYUI_SOURCE_DIR}/third_party/stb")
target_link_libraries(cydoclab_desktop PRIVATE CyDocLab::ui SDL3::SDL3)
target_compile_definitions(cydoclab_desktop PRIVATE SDL_MAIN_HANDLED)
if(TARGET CyDocLab::pdfium)
    target_link_libraries(cydoclab_desktop PRIVATE CyDocLab::pdfium)
    target_compile_definitions(cydoclab_desktop PRIVATE CYDOCLAB_APP_PDFIUM=1)
endif()
set_target_properties(cydoclab_desktop PROPERTIES CXX_EXTENSIONS OFF
    CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
if(MSVC)
    target_compile_options(cydoclab_desktop PRIVATE /utf-8 /EHsc)
endif()

set(bundle "${CMAKE_BINARY_DIR}/standalone")
set_target_properties(cydoclab_desktop PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${bundle}/app/$<0:>" LIBRARY_OUTPUT_DIRECTORY "${bundle}/app/$<0:>")
set(payload desktop.py installer.py tool.py native.py CyTool.json)
add_custom_target(cydoclab_app_payload ALL
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${bundle}/app"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${payload} "${bundle}/app"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    VERBATIM)
add_dependencies(cydoclab_desktop cydoclab_app_payload)

if(EXISTS "${PROJECT_SOURCE_DIR}/Documentation/Documentation.html")
    add_custom_target(cydoclab_app_manual
        COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${PROJECT_SOURCE_DIR}/Documentation" "${bundle}/Documentation"
        VERBATIM)
    add_dependencies(cydoclab_app_payload cydoclab_app_manual)
    configure_file("${PROJECT_SOURCE_DIR}/.CyDocBuild/vendor/CyDoc-LICENSE.txt"
        "${bundle}/LICENCES/CyDoc.txt" COPYONLY)
endif()

if(WIN32)
    add_executable(CyDocLab WIN32 native/launcher.cpp)
    target_compile_features(CyDocLab PRIVATE cxx_std_20)
    if(MSVC)
        target_compile_options(CyDocLab PRIVATE /utf-8)
    endif()
    set_target_properties(CyDocLab PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${bundle}/$<0:>")
    add_dependencies(CyDocLab cydoclab_desktop)
    add_custom_command(TARGET cydoclab_desktop POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            $<TARGET_RUNTIME_DLLS:cydoclab_desktop> $<TARGET_FILE_DIR:cydoclab_desktop>
        COMMAND_EXPAND_LISTS VERBATIM)
else()
    configure_file(CyDocLab.sh "${bundle}/CyDocLab.sh" COPYONLY FILE_PERMISSIONS
        OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
endif()
configure_file(README.md "${bundle}/LISEZ-MOI.md" COPYONLY)
configure_file("${PROJECT_SOURCE_DIR}/LICENSE" "${bundle}/LICENSE" COPYONLY)
configure_file("${CYDOCLAB_CYUI_SOURCE_DIR}/LICENSE" "${bundle}/LICENCES/CyUI.txt" COPYONLY)
configure_file("${CYDOCLAB_CYUI_SOURCE_DIR}/third_party/imgui/LICENSE.txt" "${bundle}/LICENCES/DearImGui.txt" COPYONLY)
