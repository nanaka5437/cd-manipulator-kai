cmake_minimum_required(VERSION 3.21)
project(CDManipulatorKai LANGUAGES CXX RC)
if(DEFINED CDM_SHOWINCLUDES_PREFIX)
    # The MinGW build of CMake can misdecode cl's UTF-8 Japanese output.
    set(CMAKE_CL_SHOWINCLUDES_PREFIX "${CDM_SHOWINCLUDES_PREFIX}")
    set(CMAKE_CXX_CL_SHOWINCLUDES_PREFIX "${CDM_SHOWINCLUDES_PREFIX}")
endif()
if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR "Use the MSVC x86 developer environment (32-bit).")
endif()
# Preserve upstream's static MFC / multibyte / static CRT configuration.
set(CMAKE_MFC_FLAG 1)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
file(GLOB CDM_SOURCES CONFIGURE_DEPENDS "src/*.cpp")
# ECCEDC.cpp is in the archive but is not part of upstream cdm.vcproj.
list(REMOVE_ITEM CDM_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/ECCEDC.cpp")
set(CDM_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(CDM_REVISION_HEADER "${CDM_GENERATED_DIR}/CDMRevision.h")
execute_process(
    COMMAND "${CMAKE_COMMAND}"
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
        -DOUTPUT_FILE=${CDM_REVISION_HEADER}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateRevision.cmake"
    RESULT_VARIABLE CDM_REV_RESULT)
if(NOT CDM_REV_RESULT EQUAL 0)
    message(FATAL_ERROR "Failed to generate ${CDM_REVISION_HEADER}")
endif()
add_custom_target(CdmRevision ALL
    COMMAND "${CMAKE_COMMAND}"
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
        -DOUTPUT_FILE=${CDM_REVISION_HEADER}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateRevision.cmake"
    BYPRODUCTS "${CDM_REVISION_HEADER}"
    COMMENT "Updating CDMRevision.h from git"
    VERBATIM)
# Pass the common-controls v6 manifest to the linker as well: MSBuild's
# generated manifest otherwise replaces the copy embedded by cdm.rc.
add_executable(CdManipulator WIN32 ${CDM_SOURCES} src/cdm.rc src/res/cdm.manifest)
add_dependencies(CdManipulator CdmRevision)
set_target_properties(CdManipulator PROPERTIES OUTPUT_NAME CdManipulatorKai)
set(CDM_LANG_FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/languages/English.cml"
    "${CMAKE_CURRENT_SOURCE_DIR}/languages/Japanese.cml"
    "${CMAKE_CURRENT_SOURCE_DIR}/languages/copier.cml")
set_source_files_properties(src/cdm.rc PROPERTIES
    OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/languages/English.cml;${CDM_REVISION_HEADER}")
add_custom_target(CdmLanguages ALL
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${CDM_LANG_FILES} "$<TARGET_FILE_DIR:CdManipulator>"
    DEPENDS CdManipulator ${CDM_LANG_FILES}
    VERBATIM)
option(CDM_SKIP_AUDIO_TAIL "Skip additional CD-DA reads in confirmed pregaps" ON)
if(CDM_SKIP_AUDIO_TAIL)
    target_compile_definitions(CdManipulator PRIVATE CDM_SKIP_AUDIO_TAIL)
endif()
# Compile the same darkmodelib revision used by WWWC as a separate Unicode library.
set(DMLIB_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/third_party/darkmodelib")
if(NOT EXISTS "${DMLIB_ROOT}/include/Darkmodelib.h")
    message(FATAL_ERROR "Run git submodule update --init --recursive before building.")
endif()
file(GLOB DMLIB_SOURCES CONFIGURE_DEPENDS "${DMLIB_ROOT}/src/*.cpp")
add_library(darkmodelib STATIC ${DMLIB_SOURCES})
target_compile_features(darkmodelib PRIVATE cxx_std_20)
target_include_directories(darkmodelib PUBLIC "${DMLIB_ROOT}/include")
target_compile_definitions(darkmodelib PRIVATE UNICODE _UNICODE NOMINMAX
    _WINDOWS STRICT_TYPED_ITEMIDS WIN32_LEAN_AND_MEAN VC_EXTRALEAN SUPPORT_UTF8
    _DARKMODELIB_NO_INI_CONFIG _DARKMODELIB_CUSTOM_MEM=0x002
    WINVER=0x0600 _WIN32_WINNT=0x0600)
target_compile_options(darkmodelib PRIVATE /utf-8 /Zc:__cplusplus)
target_include_directories(CdManipulator PRIVATE src "${CDM_GENERATED_DIR}")
target_compile_definitions(CdManipulator PRIVATE _MBCS WINVER=0x0600 _WIN32_WINNT=0x0600
    _CRT_SECURE_NO_WARNINGS _CRT_NONSTDC_NO_WARNINGS _AFX_SECURE_NO_WARNINGS)
target_compile_options(CdManipulator PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:/source-charset:.932 /execution-charset:.932 /Zc:forScope- /W3>)
target_link_libraries(CdManipulator PRIVATE htmlhelp winmm msimg32 darkmodelib)
add_executable(MixedDiscTests tests/MixedDiscTests.cpp)
target_include_directories(MixedDiscTests PRIVATE src)
target_compile_options(MixedDiscTests PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:/source-charset:.932 /execution-charset:.932 /W3>)
enable_testing()
add_test(NAME mixed_disc COMMAND MixedDiscTests)
