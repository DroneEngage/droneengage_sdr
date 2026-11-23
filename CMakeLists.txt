cmake_minimum_required(VERSION 3.10.0)

if(NOT WIN32)
  string(ASCII 27 Esc)
  SET(ColourReset "${Esc}[m")
  SET(ColourBold  "${Esc}[1m")
  SET(Red         "${Esc}[31m")
  SET(Green       "${Esc}[32m")
  SET(Yellow      "${Esc}[33m")
  SET(Blue        "${Esc}[34m")
  SET(Magenta     "${Esc}[35m")
  SET(Cyan        "${Esc}[36m")
  SET(White       "${Esc}[37m")
  SET(BoldRed     "${Esc}[1;31m")
  SET(BoldGreen   "${Esc}[1;32m")
  SET(BoldYellow  "${Esc}[1;33m")
  SET(BoldBlue    "${Esc}[1;34m")
  SET(BoldMagenta "${Esc}[1;35m")
  SET(BoldCyan    "${Esc}[1;36m")
  SET(BoldWhite   "${Esc}[1;37m")
endif()


if ( ${CMAKE_SOURCE_DIR} STREQUAL ${CMAKE_BINARY_DIR} )
message ("${Red} In-source builds not allowed! Create a build directory and run CMake from there.  ${ColourReset}")
message( FATAL_ERROR "${Red}In-source builds not allowed! Create a build directory and run CMake from there.${ColourReset}" )
exit(1)
endif()

# Auto-increment version on each build
set(VERSION_FILE "${CMAKE_SOURCE_DIR}/.version")

# Manually set major, minor, and bugfix versions (you can change these)
set(MAJOR_VERSION 1)
set(MINOR_VERSION 1)
set(BUGFIX_VERSION 24)


# de_common sync check: the vendored submodule must contain the commit
# recorded by this module's gitlink, so an outdated de_common can never
# build silently (e.g. module pulled without 'git submodule update').
# Bypass with -DSKIP_DE_COMMON_CHECK=ON
if (NOT SKIP_DE_COMMON_CHECK)
    find_package(Git QUIET)
    if (GIT_FOUND AND EXISTS "${CMAKE_SOURCE_DIR}/.git")
        execute_process(
            COMMAND ${GIT_EXECUTABLE} ls-tree HEAD -- src/de_common
            WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
            OUTPUT_VARIABLE DE_COMMON_GITLINK
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET)
        string(REGEX MATCH "commit ([0-9a-f]+)" DE_COMMON_MATCH "${DE_COMMON_GITLINK}")
        set(DE_COMMON_REQUIRED_COMMIT "${CMAKE_MATCH_1}")
        if (DE_COMMON_REQUIRED_COMMIT)
            execute_process(
                COMMAND ${GIT_EXECUTABLE} -C ${CMAKE_SOURCE_DIR}/src/de_common
                        merge-base --is-ancestor ${DE_COMMON_REQUIRED_COMMIT} HEAD
                RESULT_VARIABLE DE_COMMON_SYNC_RESULT
                OUTPUT_QUIET ERROR_QUIET)
            if (DE_COMMON_SYNC_RESULT STREQUAL "0")
                message(STATUS "${Green}de_common in sync (contains ${DE_COMMON_REQUIRED_COMMIT})${ColourReset}")
            else()
                message(FATAL_ERROR "${Red}src/de_common does not contain commit ${DE_COMMON_REQUIRED_COMMIT} recorded by this module. Run: git submodule update --init src/de_common  (or -DSKIP_DE_COMMON_CHECK=ON)${ColourReset}")
            endif()
        endif()
    else()
        message(STATUS "${Yellow}de_common sync check skipped (no git metadata)${ColourReset}")
    endif()
endif()


if(EXISTS ${VERSION_FILE})
    file(READ ${VERSION_FILE} CURRENT_VERSION)
    string(STRIP "${CURRENT_VERSION}" CURRENT_VERSION)
    # Extract current version components
    string(REPLACE "." ";" VERSION_LIST ${CURRENT_VERSION})
    list(LENGTH VERSION_LIST LIST_LENGTH)
    if(LIST_LENGTH EQUAL 4)
        list(GET VERSION_LIST 0 STORED_MAJOR)
        list(GET VERSION_LIST 1 STORED_MINOR)
        list(GET VERSION_LIST 2 STORED_BUGFIX)
        list(GET VERSION_LIST 3 STORED_BUILD)
        
        # Check if major, minor, or bugfix version changed
        if(NOT (${STORED_MAJOR} EQUAL ${MAJOR_VERSION} AND ${STORED_MINOR} EQUAL ${MINOR_VERSION} AND ${STORED_BUGFIX} EQUAL ${BUGFIX_VERSION}))
            set(BUILD_VERSION 0)  # Reset build when major/minor/bugfix changes
            message(STATUS "${Yellow}Version changed from ${Green}${STORED_MAJOR}.${STORED_MINOR}.${STORED_BUGFIX}.${STORED_BUILD} ${Yellow}to ${Green}${MAJOR_VERSION}.${MINOR_VERSION}.${BUGFIX_VERSION}${Yellow}, resetting build to 0${ColourReset}")
        else()
            set(BUILD_VERSION ${STORED_BUILD})  # Continue with existing build
        endif()
    else()
        set(BUILD_VERSION 0)  # Default build version
    endif()
else()
    set(BUILD_VERSION 0)  # Default build version
endif()

# Increment build version only for RELEASE builds
IF(CMAKE_BUILD_TYPE MATCHES RELEASE)
    math(EXPR BUILD_VERSION "${BUILD_VERSION} + 1")
    message(STATUS "${Yellow}Incrementing build version for RELEASE build${ColourReset}")
ELSE()
    message(STATUS "${Green}Non-release build - keeping current build version${ColourReset}")
ENDIF()

# Create new version string
set(__APP__VERSION__ "${MAJOR_VERSION}.${MINOR_VERSION}.${BUGFIX_VERSION}.${BUILD_VERSION}")

message(STATUS "${Yellow}Building version: ${Green}${__APP__VERSION__}${ColourReset}")
message(STATUS "${Yellow}To change major/minor/bugfix versions, edit MAJOR_VERSION, MINOR_VERSION, and BUGFIX_VERSION above${ColourReset}")

SET (__APP__VERSION__ "${__APP__VERSION__}")
add_definitions( -D__APP__VERSION__="${__APP__VERSION__}")
project(DE_SDR VERSION "${__APP__VERSION__}")


SET (CMAKE_C_COMPILER /usr/bin/gcc)
SET (CMAKE_CXX_COMPILER /usr/bin/g++)

#C++ Version
SET(CMAKE_CXX_STANDARD 17)
SET(CMAKE_CXX_STANDARD_REQUIRED True)

find_package(Threads REQUIRED)

# find_package(SoapySDR REQUIRED)
# find_package(liquid REQUIRED)
# find_package(rtaudio REQUIRED)
# find_package(FFTW3 REQUIRED)




#define default build
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
SET(CMAKE_BUILD_TYPE DEBUG)
ENDIF()

message ("${Yellow}=========================================================================${ColourReset}")
message ("${Yellow}CMAKE_C_COMPILER: ${Green}"  ${CMAKE_C_COMPILER} "${ColourReset}")
message ("${Yellow}CMAKE_CXX_COMPILER: ${Green}" ${CMAKE_CXX_COMPILER} "${ColourReset}")

#deceide debug or release
IF(CMAKE_BUILD_TYPE MATCHES DEBUG)
message("CMAKE_BUILD_TYPE: ${BoldYellow} DEBUG ${ColourReset}")
ELSEIF (CMAKE_BUILD_TYPE MATCHES RELEASE)
message("CMAKE_BUILD_TYPE: ${BoldGreen} RELEASE ${ColourReset}")
ENDIF()

# adding CMAKE_CXX_FLAGS properly
add_compile_options(
  -Wno-return-type 
  -Wno-address-of-packed-member
  -Werror=unused-variable
  -Werror=unused-result
  $<$<CONFIG:DEBUG>:-g3>
  $<$<CONFIG:DEBUG>:-Og>
  $<$<CONFIG:RELEASE>:-O2>
  $<$<CONFIG:RELEASE>:-Werror=parentheses>
)

# adding DEFINEs
add_compile_definitions(
    $<$<CONFIG:DEBUG>:DEBUG>
    $<$<CONFIG:RELEASE>:RELEASE>
)

# add_link_options(
#   $<$<CONFIG:DEBUG>:>
#   $<$<CONFIG:RELEASE>:>
# )

set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--no-export-dynamic")


SET(OUTPUT_DIRECTORY ${PROJECT_SOURCE_DIR}/bin)
file(MAKE_DIRECTORY ${OUTPUT_DIRECTORY})
SET(EXECUTABLE_OUTPUT_PATH ${OUTPUT_DIRECTORY})


#add_subdirectory(src)

option(DE_SIM_BUILD "Also build de_sdr_sim, the sim-mode sdr module" OFF)

file(GLOB folder_src "./src/*.cpp")
# main_sim.cpp is the sim-only entry point; the production file list must
# not see it (its DE_EXPECT_SIM(true) marks the boundary if it is).
# The glob may store the path in a form list(REMOVE_ITEM) does not match
# literally, so filter on the file name suffix.
list(FILTER folder_src EXCLUDE REGEX "main_sim\\.cpp$")
file(GLOB folder_de_sim "./src/de_common/de_sim/*.cpp")
file(GLOB folder_common "./src/de_common/de_databus/*.cpp")
file(GLOB folder_common1 "./src/de_common/helpers/*.cpp")
file(GLOB folder_sdr "./src/sdr/*.cpp")
# sdr_virtual.cpp is sim-only (GL-0138): the production binary must carry
# no CSDRVirtualDevice symbol. Same glob-form caveat as main_sim.cpp.
list(FILTER folder_sdr EXCLUDE REGEX "sdr_virtual\.cpp$")
list(FILTER folder_sdr EXCLUDE REGEX "sdr_sim\.cpp$")



set(files ${folder_src} ${folder_common} ${folder_common1} ${folder_sdr})

include_directories(${PROJECT_SOURCE_DIR}/3rdparty)

add_executable( OUTPUT_BINARY ${files})

# Link the required libraries
target_link_libraries(OUTPUT_BINARY 
    SoapySDR
    liquid
    fftw3f
)

set_target_properties( OUTPUT_BINARY 
                PROPERTIES 
                    OUTPUT_NAME "de_sdr"
                )


target_link_libraries(OUTPUT_BINARY  Threads::Threads)

target_compile_options(OUTPUT_BINARY
    PRIVATE
        -Wall
        -Wno-return-type-c-linkage
)


# The sim build (GL-0137): same sources plus the sim entry point and the
# de_common sim layer, with DE_SIM_BUILD=1 scoped to this target only.
if(DE_SIM_BUILD)

add_executable( OUTPUT_BINARY_SIM ${files} ${folder_de_sim} "${CMAKE_CURRENT_SOURCE_DIR}/src/main_sim.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/sdr/sdr_virtual.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/src/sdr/sdr_sim.cpp")

target_link_libraries(OUTPUT_BINARY_SIM
    SoapySDR
    liquid
    fftw3f
)

set_target_properties( OUTPUT_BINARY_SIM
                PROPERTIES
                    OUTPUT_NAME "de_sdr_sim"
                )

target_link_libraries(OUTPUT_BINARY_SIM  Threads::Threads)

target_compile_definitions(OUTPUT_BINARY_SIM PRIVATE DE_SIM_BUILD=1)

target_compile_options(OUTPUT_BINARY_SIM
    PRIVATE
        -Wall
        -Wno-return-type-c-linkage
)

endif()

configure_file(de_sdr.config.module.json ${OUTPUT_DIRECTORY}/de_sdr.config.module.json COPYONLY)


message ("${Yellow}=========================================================================${ColourReset}")

