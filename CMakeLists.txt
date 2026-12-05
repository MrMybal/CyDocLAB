cmake_minimum_required(VERSION 3.21)
project(CyDocLab VERSION 0.1.3 LANGUAGES CXX)

option(CYDOCLAB_BUILD_APP "Build the standalone CyDocLab desktop application" OFF)
option(CYDOCLAB_WITH_MCP "Build the optional CyMCPSDK integration" OFF)
option(CYDOCLAB_BUILD_MCP_SERVER "Build the native stdio MCP server (Windows/Linux)" OFF)
if(CYDOCLAB_BUILD_MCP_SERVER)
    set(CYDOCLAB_WITH_MCP ON)
endif()
if(CYDOCLAB_BUILD_APP)
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(GenerateExportHeader)

find_package(qpdf 12 CONFIG REQUIRED)

option(BUILD_SHARED_LIBS "Build CyDocLab as a shared library" OFF)
add_library(cydoclab src/document.cpp src/pdf.cpp src/pdf_revisions.cpp src/model.cpp
    src/metadata.cpp src/metadata_formats.cpp src/findings.cpp)
add_library(CyDocLab::cydoclab ALIAS cydoclab)
target_compile_features(cydoclab PUBLIC cxx_std_20)
target_link_libraries(cydoclab PRIVATE qpdf::libqpdf)
target_include_directories(cydoclab PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
)
set_target_properties(cydoclab PROPERTIES
    CXX_EXTENSIONS OFF
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES
    VERSION "${PROJECT_VERSION}"
    SOVERSION "${PROJECT_VERSION_MAJOR}"
)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/include/cydoclab")
generate_export_header(cydoclab
    EXPORT_FILE_NAME "${CMAKE_CURRENT_BINARY_DIR}/include/cydoclab/export.hpp"
)
if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(cydoclab PUBLIC CYDOCLAB_STATIC_DEFINE)
endif()

install(TARGETS cydoclab EXPORT CyDocLabTargets)
install(DIRECTORY include/cydoclab DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    PATTERN "mcp.hpp" EXCLUDE
    PATTERN "pdf_view.hpp" EXCLUDE PATTERN "ocr.hpp" EXCLUDE PATTERN "visual.hpp" EXCLUDE
    PATTERN "office.hpp" EXCLUDE PATTERN "pdf_signatures.hpp" EXCLUDE PATTERN "eidas.hpp" EXCLUDE
    PATTERN "eidas_sync.hpp" EXCLUDE PATTERN "eidas_archive.hpp" EXCLUDE)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/include/cydoclab/export.hpp"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/cydoclab")
install(FILES LICENSE DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/CyDocLab")

option(CYDOCLAB_WITH_PDFIUM "Build static PDF rendering and positioned text extraction" OFF)
option(CYDOCLAB_WITH_OCR "Build Tesseract OCR and PDF scan comparison (includes PDFium)" OFF)
option(CYDOCLAB_WITH_VISUAL "Build flattened scan forensics (includes PDFium)" OFF)
if(CYDOCLAB_WITH_PDFIUM OR CYDOCLAB_WITH_OCR OR CYDOCLAB_WITH_VISUAL)
    set(CYDOCLAB_WITH_PDFIUM ON)
    if(NOT TARGET pdfium)
        find_package(PDFium CONFIG REQUIRED)
    endif()
    add_library(cydoclab_pdfium src/pdf_view.cpp)
    add_library(CyDocLab::pdfium ALIAS cydoclab_pdfium)
    target_link_libraries(cydoclab_pdfium PUBLIC CyDocLab::cydoclab PRIVATE pdfium)
    if(WIN32)
        target_compile_definitions(cydoclab_pdfium PRIVATE NOMINMAX)
    endif()
    set_target_properties(cydoclab_pdfium PROPERTIES
        EXPORT_NAME pdfium
        CXX_EXTENSIONS OFF
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN YES
        VERSION "${PROJECT_VERSION}"
        SOVERSION "${PROJECT_VERSION_MAJOR}"
    )
    generate_export_header(cydoclab_pdfium
        EXPORT_FILE_NAME "${CMAKE_CURRENT_BINARY_DIR}/include/cydoclab/pdfium_export.hpp")
    if(NOT BUILD_SHARED_LIBS)
        target_compile_definitions(cydoclab_pdfium PUBLIC CYDOCLAB_PDFIUM_STATIC_DEFINE)
    endif()
    install(TARGETS cydoclab_pdfium EXPORT CyDocLabTargets)
    install(FILES include/cydoclab/pdf_view.hpp "${CMAKE_CURRENT_BINARY_DIR}/include/cydoclab/pdfium_export.hpp"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/cydoclab")
endif()

if(CYDOCLAB_WITH_OCR)
    find_package(Tesseract 5 CONFIG REQUIRED)
    find_package(utf8proc CONFIG REQUIRED)
    add_library(cydoclab_ocr src/ocr.cpp src/ocr_compare.cpp src/module_findings.cpp)
    target_compile_definitions(cydoclab_ocr PRIVATE CYDOCLAB_FINDINGS_OCR)
    add_library(CyDocLab::ocr ALIAS cydoclab_ocr)
    target_link_libraries(cydoclab_ocr PUBLIC CyDocLab::pdfium PRIVATE Tesseract::libtesseract utf8proc::utf8proc)
    set_target_properties(cydoclab_ocr PROPERTIES
        EXPORT_NAME ocr
        CXX_EXTENSIONS OFF
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN YES
        VERSION "${PROJECT_VERSION}"
        SOVERSION "${PROJECT_VERSION_MAJOR}"
    )
    generate_export_header(cydoclab_ocr
        EXPORT_FILE_NAME "${CMAKE_CURRENT_BINARY_DIR}/include/cydoclab/ocr_export.hpp")
    if(NOT BUILD_SHARED_LIBS)
        target_compile_definitions(cydoclab_ocr PUBLIC CYDOCLAB_OCR_STATIC_DEFINE)
    endif()
    install(TARGETS cydoclab_ocr EXPORT CyDocLabTargets)
    install(FILES include/cydoclab/ocr.hpp "${CMAKE_CURRENT_BINARY_DIR}/include/cydoclab/ocr_export.hpp"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/cydoclab")
endif()

if(CYDOCLAB_WITH_VISUAL)
    if(NOT TARGET CyImageLab::CyImageLab)
        find_package(CyImageLab 0.1.0 CONFIG REQUIRED)
    endif()
    add_library(cydoclab_visual src/visual.cpp src/visual_duplicates.cpp src/visual_pixels.cpp src/module_findings.cpp)
    target_compile_definitions(cydoclab_visual PRIVATE CYDOCLAB_FINDINGS_VISUAL)
    add_library(CyDocLab::visual ALIAS cydoclab_visual)
    target_link_libraries(cydoclab_visual PUBLIC CyDocLab::pdfium PRIVATE CyImageLab::CyImageLab)
    set_target_properties(cydoclab_visual PROPERTIES
        EXPORT_NAME visual
        CXX_EXTENSIONS OFF
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN YES
        VERSION "${PROJECT_VERSION}"
        SOVERSION "${PROJECT_VERSION_MAJOR}"
    )
    generate_export_header(cydoclab_visual
        EXPORT_FILE_NAME "${CMAKE_CURRENT_BINARY_DIR}/include/cydoclab/visual_export.hpp")
    if(NOT BUILD_SHARED_LIBS)
        target_compile_definitions(cydoclab_visual PUBLIC CYDOCLAB_VISUAL_STATIC_DEFINE)
    endif()
    install(TARGETS cydoclab_visual EXPORT CyDocLabTargets)
    install(FILES include/cydoclab/visual.hpp "${CMAKE_CURRENT_BINARY_DIR}/include/cydoclab/visual_export.hpp"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/cydoclab")
endif()

option(CYDOCLAB_WITH_OFFICE "Build static Office document inspection" OFF)
if(CYDOCLAB_WITH_OFFICE)
    find_package(miniz CONFIG REQUIRED)
    find_package(pugixml CONFIG REQUIRED)
    add_library(cydoclab_office src/office.cpp src/office_package.cpp src/office_compound.cpp src/module_findings.cpp)
    target_compile_definitions(cydoclab_office PRIVATE CYDOCLAB_FINDINGS_OFFICE)
    add_library(CyDocLab::office ALIAS cydoclab_office)
    target_link_libraries(cydoclab_office PUBLIC CyDocLab::cydoclab PRIVATE miniz::miniz pugixml::pugixml)
    set_target_properties(cydoclab_office PROPERTIES
        EXPORT_NAME office
        CXX_EXTENSIONS OFF
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN YES
        VERSION "${PROJECT_VERSION}"
        SOVERSION "${PROJECT_VERSION_MAJOR}"
    )
    generate_export_header(cydoclab_office
        EXPORT_FILE_NAME "${CMAKE_CURRENT_BINARY_DIR}/include/cydoclab/office_export.hpp")
    if(NOT BUILD_SHARED_LIBS)
        target_compile_definitions(cydoclab_office PUBLIC CYDOCLAB_OFFICE_STATIC_DEFINE)
    endif()
    install(TARGETS cydoclab_office EXPORT CyDocLabTargets)
    install(FILES include/cydoclab/office.hpp "${CMAKE_CURRENT_BINARY_DIR}/include/cydoclab/office_export.hpp"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/cydoclab")
endif()

option(CYDOCLAB_WITH_SIGNATURES "Build cryptographic PDF signature verification" OFF)
option(CYDOCLAB_WITH_EIDAS "Build offline verification of EU trusted lists and certificate qualification" OFF)
option(CYDOCLAB_WITH_EIDAS_SYNC "Build automatic synchronization and caching of EU trusted lists" OFF)
option(CYDOCLAB_WITH_EIDAS_ARCHIVE "Verify closed trusted lists in timestamped ASiC-E archives" OFF)
option(CYDOCLAB_WITH_EIDAS_REVOCATION_FETCH "Allow HTTP retrieval of ASiC-E revocation evidence" OFF)
if(CYDOCLAB_WITH_EIDAS_REVOCATION_FETCH)
    set(CYDOCLAB_WITH_EIDAS_ARCHIVE ON)
endif()
if(CYDOCLAB_WITH_EIDAS_SYNC OR CYDOCLAB_WITH_EIDAS_ARCHIVE)
    set(CYDOCLAB_WITH_EIDAS ON)
endif()
if(CYDOCLAB_WITH_EIDAS)
    set(CYDOCLAB_WITH_SIGNATURES ON)
endif()
if(CYDOCLAB_WITH_SIGNATURES)
    find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)
    add_library(cydoclab_signatures src/pdf_signatures.cpp src/pdf_signature_crypto.cpp
        src/pdf_doc_mdp.cpp src/pdf_field_mdp.cpp src/pdf_mdp_objects.cpp src/pdf_page_templates.cpp
        src/pdf_dss.cpp src/pdf_pades.cpp src/pdf_pades_revocation.cpp src/pdf_pades_crl.cpp src/module_findings.cpp)
    target_compile_definitions(cydoclab_signatures PRIVATE CYDOCLAB_FINDINGS_SIGNATURES)
    add_library(CyDocLab::signatures ALIAS cydoclab_signatures)
    target_link_libraries(cydoclab_signatures PUBLIC CyDocLab::cydoclab PRIVATE qpdf::libqpdf OpenSSL::Crypto)
    if(CYDOCLAB_WITH_EIDAS)
        find_package(LibXml2 2.14 CONFIG QUIET)
        if(NOT LibXml2_FOUND)
            find_package(LibXml2 2.14 REQUIRED)
        endif()
        target_sources(cydoclab_signatures PRIVATE src/eidas_xml.cpp src/eidas.cpp src/eidas_certificate.cpp src/pdf_eidas.cpp)
        target_link_libraries(cydoclab_signatures PRIVATE LibXml2::LibXml2)
        target_compile_definitions(cydoclab_signatures PUBLIC CYDOCLAB_EIDAS_ENABLED=1)
        if(CYDOCLAB_WITH_EIDAS_SYNC OR CYDOCLAB_WITH_EIDAS_ARCHIVE)
            target_sources(cydoclab_signatures PRIVATE src/eidas_cache_file.cpp)
        endif()
        if(CYDOCLAB_WITH_EIDAS_SYNC OR CYDOCLAB_WITH_EIDAS_REVOCATION_FETCH)
            find_package(CURL 7.85 REQUIRED)
            target_sources(cydoclab_signatures PRIVATE src/eidas_download.cpp)
            target_link_libraries(cydoclab_signatures PRIVATE CURL::libcurl)
        endif()
        if(CYDOCLAB_WITH_EIDAS_SYNC)
            target_sources(cydoclab_signatures PRIVATE src/eidas_sync.cpp src/eidas_cache.cpp)
            target_compile_definitions(cydoclab_signatures PUBLIC CYDOCLAB_EIDAS_SYNC_ENABLED=1)
            install(FILES include/cydoclab/eidas_sync.hpp DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/cydoclab")
        endif()
        if(CYDOCLAB_WITH_EIDAS_ARCHIVE)
            find_package(miniz CONFIG REQUIRED)
            target_sources(cydoclab_signatures PRIVATE src/eidas_archive.cpp src/eidas_archive_timestamps.cpp
                src/eidas_archive_revocation.cpp)
            target_link_libraries(cydoclab_signatures PRIVATE miniz::miniz)
            target_compile_definitions(cydoclab_signatures PUBLIC CYDOCLAB_EIDAS_ARCHIVE_ENABLED=1)
            install(FILES include/cydoclab/eidas_archive.hpp DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/cydoclab")
        endif()
        if(CYDOCLAB_WITH_EIDAS_REVOCATION_FETCH)
            target_compile_definitions(cydoclab_signatures PUBLIC CYDOCLAB_EIDAS_REVOCATION_FETCH_ENABLED=1)
        endif()
    else()
        target_sources(cydoclab_signatures PRIVATE src/eidas_disabled.cpp)
    endif()
    set_target_properties(cydoclab_signatures PROPERTIES
        EXPORT_NAME signatures
        CXX_EXTENSIONS OFF
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN YES
        VERSION "${PROJECT_VERSION}"
        SOVERSION "${PROJECT_VERSION_MAJOR}"
    )
    generate_export_header(cydoclab_signatures
        EXPORT_FILE_NAME "${CMAKE_CURRENT_BINARY_DIR}/include/cydoclab/signatures_export.hpp")
    if(NOT BUILD_SHARED_LIBS)
        target_compile_definitions(cydoclab_signatures PUBLIC CYDOCLAB_SIGNATURES_STATIC_DEFINE)
    endif()
    install(TARGETS cydoclab_signatures EXPORT CyDocLabTargets)
    install(FILES include/cydoclab/pdf_signatures.hpp include/cydoclab/eidas.hpp
        "${CMAKE_CURRENT_BINARY_DIR}/include/cydoclab/signatures_export.hpp"
        DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/cydoclab")
endif()

if(CYDOCLAB_WITH_MCP)
    include(cmake/Mcp.cmake)
endif()

set(package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/CyDocLab")
install(EXPORT CyDocLabTargets NAMESPACE CyDocLab:: DESTINATION "${package_dir}")
configure_package_config_file(cmake/CyDocLabConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/CyDocLabConfig.cmake"
    INSTALL_DESTINATION "${package_dir}"
)
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/CyDocLabConfigVersion.cmake"
    COMPATIBILITY SameMinorVersion
)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/CyDocLabConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/CyDocLabConfigVersion.cmake"
    DESTINATION "${package_dir}"
)

option(CYDOCLAB_BUILD_TESTS "Build CyDocLab tests" ${PROJECT_IS_TOP_LEVEL})
if(CYDOCLAB_BUILD_TESTS)
    enable_testing()
    add_executable(cydoclab_tests tests/core.cpp)
    target_link_libraries(cydoclab_tests PRIVATE CyDocLab::cydoclab)
    if(CYDOCLAB_WITH_PDFIUM)
        target_link_libraries(cydoclab_tests PRIVATE CyDocLab::pdfium)
        target_compile_definitions(cydoclab_tests PRIVATE CYDOCLAB_TEST_PDFIUM)
        if(WIN32)
            add_custom_command(TARGET cydoclab_tests POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "$<TARGET_FILE:pdfium>" "$<TARGET_FILE_DIR:cydoclab_tests>"
                VERBATIM)
        endif()
    endif()
    if(WIN32)
        add_custom_command(TARGET cydoclab_tests POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<TARGET_FILE:qpdf::libqpdf>" "$<TARGET_FILE_DIR:cydoclab_tests>"
            VERBATIM)
    endif()
    add_test(NAME cydoclab.core COMMAND cydoclab_tests)
    if(CYDOCLAB_WITH_MCP)
        add_executable(cydoclab_mcp_tests tests/mcp.cpp)
        target_link_libraries(cydoclab_mcp_tests PRIVATE CyDocLab::mcp CyMCP::Insight)
        if(CYMCP_ENABLE_INSIGHT OR CyMCPSDK_INSIGHT_ENABLED)
            target_link_libraries(cydoclab_mcp_tests PRIVATE CyInsightLib::Trace)
        endif()
        if(WIN32)
            add_custom_command(TARGET cydoclab_mcp_tests POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    $<TARGET_RUNTIME_DLLS:cydoclab_mcp_tests> "$<TARGET_FILE_DIR:cydoclab_mcp_tests>"
                COMMAND_EXPAND_LISTS VERBATIM)
        endif()
        foreach(suite discovery grep documentation access calls parallel insight)
            add_test(NAME cydoclab.mcp.${suite} COMMAND cydoclab_mcp_tests ${suite})
            set_tests_properties(cydoclab.mcp.${suite} PROPERTIES TIMEOUT 45)
        endforeach()
        if(CYDOCLAB_BUILD_MCP_SERVER)
            find_package(Python3 COMPONENTS Interpreter QUIET)
            if(Python3_Interpreter_FOUND)
                add_test(NAME cydoclab.mcp.stdio COMMAND "${Python3_EXECUTABLE}"
                    "${PROJECT_SOURCE_DIR}/tests/test_mcp_stdio.py" --server $<TARGET_FILE:cydoclab_mcp_server>)
                set_tests_properties(cydoclab.mcp.stdio PROPERTIES TIMEOUT 60)
                if(EXISTS "${PROJECT_SOURCE_DIR}/Documentation/Documentation.html")
                    set(default_mode_args)
                    if(CYMCP_BUILD_CODE_MODE)
                        list(APPEND default_mode_args --code-mode)
                    endif()
                    add_test(NAME cydoclab.mcp.defaults COMMAND "${Python3_EXECUTABLE}"
                        "${PROJECT_SOURCE_DIR}/tests/test_mcp_stdio.py" --server $<TARGET_FILE:cydoclab_mcp_server>
                        --defaults ${default_mode_args})
                    set_tests_properties(cydoclab.mcp.defaults PROPERTIES TIMEOUT 60)
                    add_test(NAME cydoclab.mcp.manual COMMAND "${Python3_EXECUTABLE}"
                        "${PROJECT_SOURCE_DIR}/tests/test_mcp_stdio.py" --server $<TARGET_FILE:cydoclab_mcp_server>
                        --documentation-root "${PROJECT_SOURCE_DIR}/Documentation")
                    set_tests_properties(cydoclab.mcp.manual PROPERTIES TIMEOUT 60)
                endif()
                if(CYMCP_BUILD_CODE_MODE)
                    add_test(NAME cydoclab.mcp.stdio_code COMMAND "${Python3_EXECUTABLE}"
                        "${PROJECT_SOURCE_DIR}/tests/test_mcp_stdio.py" --server $<TARGET_FILE:cydoclab_mcp_server> --code-mode)
                    set_tests_properties(cydoclab.mcp.stdio_code PROPERTIES TIMEOUT 60)
                endif()
            endif()
        endif()
    endif()
    if(CYDOCLAB_WITH_SIGNATURES)
        add_executable(cydoclab_signatures_tests tests/signatures.cpp)
        target_link_libraries(cydoclab_signatures_tests PRIVATE CyDocLab::signatures OpenSSL::Crypto)
        if(CYDOCLAB_WITH_EIDAS_ARCHIVE)
            target_link_libraries(cydoclab_signatures_tests PRIVATE miniz::miniz)
        endif()
        if(WIN32)
            add_custom_command(TARGET cydoclab_signatures_tests POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    $<TARGET_RUNTIME_DLLS:cydoclab_signatures_tests> "$<TARGET_FILE_DIR:cydoclab_signatures_tests>"
                COMMAND_EXPAND_LISTS VERBATIM)
        endif()
        add_test(NAME cydoclab.signatures COMMAND cydoclab_signatures_tests)
    endif()
    if(CYDOCLAB_WITH_OFFICE)
        add_executable(cydoclab_office_tests tests/office.cpp)
        target_link_libraries(cydoclab_office_tests PRIVATE CyDocLab::office miniz::miniz)
        if(WIN32)
            add_custom_command(TARGET cydoclab_office_tests POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    $<TARGET_RUNTIME_DLLS:cydoclab_office_tests> "$<TARGET_FILE_DIR:cydoclab_office_tests>"
                COMMAND_EXPAND_LISTS VERBATIM)
        endif()
        add_test(NAME cydoclab.office COMMAND cydoclab_office_tests)
    endif()
    if(CYDOCLAB_WITH_VISUAL)
        add_executable(cydoclab_visual_tests tests/visual.cpp)
        target_link_libraries(cydoclab_visual_tests PRIVATE CyDocLab::visual)
        if(WIN32)
            add_custom_command(TARGET cydoclab_visual_tests POST_BUILD
                COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    $<TARGET_RUNTIME_DLLS:cydoclab_visual_tests> "$<TARGET_FILE_DIR:cydoclab_visual_tests>"
                COMMAND_EXPAND_LISTS VERBATIM)
        endif()
        add_test(NAME cydoclab.visual COMMAND cydoclab_visual_tests)
    endif()
    if(CYDOCLAB_WITH_OCR)
        set(CYDOCLAB_TEST_TESSDATA "" CACHE PATH "Directory containing eng.traineddata for the OCR integration test")
        if(CYDOCLAB_TEST_TESSDATA)
            add_executable(cydoclab_ocr_tests tests/ocr.cpp)
            target_link_libraries(cydoclab_ocr_tests PRIVATE CyDocLab::ocr)
            if(WIN32)
                add_custom_command(TARGET cydoclab_ocr_tests POST_BUILD
                    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                        $<TARGET_RUNTIME_DLLS:cydoclab_ocr_tests> "$<TARGET_FILE_DIR:cydoclab_ocr_tests>"
                    COMMAND_EXPAND_LISTS VERBATIM)
            endif()
            add_test(NAME cydoclab.ocr COMMAND cydoclab_ocr_tests "${CYDOCLAB_TEST_TESSDATA}")
        endif()
    endif()
endif()

if(CYDOCLAB_BUILD_APP)
    add_subdirectory(app)
endif()
