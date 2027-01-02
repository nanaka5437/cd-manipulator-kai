# Generates CDMRevision.h from git metadata (MPC-BE style).
# Invoked both at configure time and as a pre-build custom target.

if(NOT DEFINED SOURCE_DIR OR NOT DEFINED OUTPUT_FILE)
    message(FATAL_ERROR "SOURCE_DIR and OUTPUT_FILE must be defined.")
endif()

set(REV_DESCRIBE "unknown")
set(REV_DATE "0")
set(REV_BRANCH "LOCAL")
set(REV_HASH "0")
set(REV_TAG "")
set(REV_NUM 0)
set(REV_HAS_GIT 0)

find_program(GIT_EXECUTABLE git)
if(GIT_EXECUTABLE)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" describe --long --tags
        WORKING_DIRECTORY "${SOURCE_DIR}"
        RESULT_VARIABLE _describe_res
        OUTPUT_VARIABLE _describe_out
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(_describe_res EQUAL 0 AND _describe_out MATCHES "^(.+)-([0-9]+)-g([0-9a-fA-F]+)$")
        set(REV_DESCRIBE "${_describe_out}")
        set(REV_TAG "${CMAKE_MATCH_1}")
        set(REV_NUM "${CMAKE_MATCH_2}")
        set(REV_HASH "${CMAKE_MATCH_3}")
    else()
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" rev-parse --short HEAD
            WORKING_DIRECTORY "${SOURCE_DIR}"
            RESULT_VARIABLE _hash_res
            OUTPUT_VARIABLE _hash_out
            ERROR_QUIET
            OUTPUT_STRIP_TRAILING_WHITESPACE
        )
        if(_hash_res EQUAL 0 AND NOT _hash_out STREQUAL "")
            set(REV_HASH "${_hash_out}")
            set(REV_DESCRIBE "${_hash_out}")
        endif()
    endif()

    execute_process(
        COMMAND "${GIT_EXECUTABLE}" symbolic-ref --short HEAD
        WORKING_DIRECTORY "${SOURCE_DIR}"
        RESULT_VARIABLE _branch_res
        OUTPUT_VARIABLE _branch_out
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(_branch_res EQUAL 0 AND NOT _branch_out STREQUAL "")
        set(REV_BRANCH "${_branch_out}")
    endif()

    execute_process(
        COMMAND "${GIT_EXECUTABLE}" log -1 --date=format:%Y-%m-%d --pretty=format:%ad
        WORKING_DIRECTORY "${SOURCE_DIR}"
        RESULT_VARIABLE _date_res
        OUTPUT_VARIABLE _date_out
        ERROR_QUIET
        OUTPUT_STRIP_TRAILING_WHITESPACE
    )
    if(_date_res EQUAL 0 AND NOT _date_out STREQUAL "")
        set(REV_DATE "${_date_out}")
    endif()

    if(NOT REV_HASH STREQUAL "0" AND NOT REV_DATE STREQUAL "0")
        set(REV_HAS_GIT 1)
    endif()
endif()

# Clamp to 16-bit unsigned range for Windows VS_VERSION_INFO FILEVERSION.
if(REV_NUM GREATER 65535)
    set(REV_FILE_NUM 65535)
else()
    set(REV_FILE_NUM "${REV_NUM}")
endif()

# Read CDM_BASE_VERSION from src/CDMVersion.h so APP_VERSION can be emitted as
# a single string literal (rc.exe does not reliably concatenate string literals).
set(CDM_BASE_VERSION "")
if(EXISTS "${SOURCE_DIR}/src/CDMVersion.h")
    file(READ "${SOURCE_DIR}/src/CDMVersion.h" _ver_header)
    if(_ver_header MATCHES "#define[ \t]+CDM_BASE_VERSION[ \t]+\"([^\"]+)\"")
        set(CDM_BASE_VERSION "${CMAKE_MATCH_1}")
    endif()
endif()

set(_branch_suffix "")
if(NOT REV_BRANCH STREQUAL "main" AND NOT REV_BRANCH STREQUAL "master" AND NOT REV_BRANCH STREQUAL "LOCAL")
    set(_branch_suffix ".${REV_BRANCH}")
endif()

if(REV_HAS_GIT AND NOT CDM_BASE_VERSION STREQUAL "")
    set(CDM_GENERATED_APP_VERSION "${CDM_BASE_VERSION}${_branch_suffix} (git-${REV_DATE}-${REV_HASH})")
elseif(NOT CDM_BASE_VERSION STREQUAL "")
    set(CDM_GENERATED_APP_VERSION "${CDM_BASE_VERSION}")
endif()

set(_content "#pragma once\n// ${REV_DESCRIBE}\n#define REV_DATE \"${REV_DATE}\"\n#define REV_BRANCH \"${REV_BRANCH}\"\n#define REV_HASH \"${REV_HASH}\"\n#define REV_TAG \"${REV_TAG}\"\n#define REV_NUM ${REV_NUM}\n#define REV_FILE_NUM ${REV_FILE_NUM}\n")
if(DEFINED CDM_GENERATED_APP_VERSION AND NOT CDM_GENERATED_APP_VERSION STREQUAL "")
    string(APPEND _content "#define CDM_GENERATED_APP_VERSION \"${CDM_GENERATED_APP_VERSION}\"\n")
endif()

set(_write TRUE)
if(EXISTS "${OUTPUT_FILE}")
    file(READ "${OUTPUT_FILE}" _existing)
    if(_existing STREQUAL _content)
        set(_write FALSE)
    endif()
endif()

if(_write)
    get_filename_component(_out_dir "${OUTPUT_FILE}" DIRECTORY)
    file(MAKE_DIRECTORY "${_out_dir}")
    file(WRITE "${OUTPUT_FILE}" "${_content}")
endif()
