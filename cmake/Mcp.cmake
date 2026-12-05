if(CMAKE_VERSION VERSION_LESS 3.24)
    message(FATAL_ERROR "The CyMCPSDK integration requires CMake 3.24 or newer")
endif()

set(CYDOCLAB_CYMCP_SOURCE_DIR "" CACHE PATH "Optional CyMCPSDK 0.8.0 source checkout")
option(CYMCP_BUILD_CODE_MODE "Build embedded JavaScript orchestration" ON)
if(CYMCP_ENABLE_INSIGHT AND NOT TARGET CyInsightLib::CyInsightLib AND NOT FETCHCONTENT_SOURCE_DIR_CYINSIGHTLIB)
    # Import in the host scope so its application/tests can own and read the
    # very same shared runtime that the SDK links in its child directory.
    find_package(CyInsightLib 0.1.1 CONFIG QUIET)
endif()
if(NOT TARGET CyMCP::Core)
    if(CYDOCLAB_CYMCP_SOURCE_DIR)
        # Scope dependency options locally; the core adapter also builds on Android.
        set(CYMCP_BUILD_HTTP OFF)
        set(CYMCP_BUILD_PLATFORM ${CYDOCLAB_BUILD_MCP_SERVER})
        set(CYMCP_BUILD_MCP ${CYDOCLAB_BUILD_MCP_SERVER})
        set(CYMCP_BUILD_AI OFF)
        set(CYMCP_BUILD_LOCAL OFF)
        set(CYMCP_BUILD_EXAMPLES OFF)
        set(CYMCP_BUILD_TESTS OFF)
        add_subdirectory("${CYDOCLAB_CYMCP_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/cymcp")
    else()
        find_package(CyMCPSDK 0.8.0 EXACT CONFIG REQUIRED)
    endif()
endif()
if(CYMCP_BUILD_CODE_MODE AND NOT TARGET CyMCP::CodeMode)
    message(FATAL_ERROR "Code Mode requested but CyMCP::CodeMode is unavailable; rebuild CyMCPSDK with CYMCP_BUILD_CODE_MODE=ON")
endif()

add_library(cydoclab_mcp STATIC src/mcp.cpp)
add_library(CyDocLab::mcp ALIAS cydoclab_mcp)
set_target_properties(cydoclab_mcp PROPERTIES EXPORT_NAME mcp POSITION_INDEPENDENT_CODE ON CXX_EXTENSIONS OFF)
target_link_libraries(cydoclab_mcp PUBLIC CyDocLab::cydoclab CyMCP::Core PRIVATE CyMCP::Insight)
if(CYMCP_BUILD_CODE_MODE)
    target_link_libraries(cydoclab_mcp PUBLIC CyMCP::CodeMode)
    target_compile_definitions(cydoclab_mcp PUBLIC CYDOCLAB_MCP_CODE_MODE=1)
endif()
if(MSVC)
    target_compile_options(cydoclab_mcp PRIVATE /utf-8 /EHsc)
endif()
install(TARGETS cydoclab_mcp EXPORT CyDocLabTargets)
install(FILES include/cydoclab/mcp.hpp DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/cydoclab")

if(CYDOCLAB_BUILD_MCP_SERVER)
    if(ANDROID OR NOT TARGET CyMCP::MCP)
        message(FATAL_ERROR "The stdio server needs CyMCP::MCP on a desktop platform; Android hosts use CyDocLab::mcp directly")
    endif()
    add_executable(cydoclab_mcp_server app/mcp_main.cpp)
    target_link_libraries(cydoclab_mcp_server PRIVATE CyDocLab::mcp CyMCP::MCP CyMCP::Insight)
    target_compile_definitions(cydoclab_mcp_server PRIVATE CYDOCLAB_MCP_APP_VERSION="${PROJECT_VERSION}")
    if(UNIX AND NOT APPLE)
        set_target_properties(cydoclab_mcp_server PROPERTIES
            BUILD_RPATH_USE_ORIGIN ON BUILD_RPATH "$ORIGIN;$ORIGIN/lib"
            INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}")
    endif()
    if(EXISTS "${PROJECT_SOURCE_DIR}/Documentation/Documentation.html")
        add_custom_command(TARGET cydoclab_mcp_server POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_directory "${PROJECT_SOURCE_DIR}/Documentation"
                "$<TARGET_FILE_DIR:cydoclab_mcp_server>/Documentation" VERBATIM)
    endif()
    if(WIN32)
        add_custom_command(TARGET cydoclab_mcp_server POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                $<TARGET_RUNTIME_DLLS:cydoclab_mcp_server> "$<TARGET_FILE_DIR:cydoclab_mcp_server>"
            COMMAND_EXPAND_LISTS VERBATIM)
    endif()
    install(TARGETS cydoclab_mcp_server RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
    if(WIN32)
        install(FILES $<TARGET_RUNTIME_DLLS:cydoclab_mcp_server> DESTINATION "${CMAKE_INSTALL_BINDIR}")
    endif()
    if(EXISTS "${PROJECT_SOURCE_DIR}/Documentation/Documentation.html")
        install(DIRECTORY "${PROJECT_SOURCE_DIR}/Documentation/"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/CyDocLab/Documentation")
    endif()
    install(FILES "${PROJECT_SOURCE_DIR}/docs/MCP.md"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/CyDocLab")
endif()
