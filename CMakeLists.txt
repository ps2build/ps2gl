cmake_minimum_required(VERSION 3.13)

# Set the toolchain file before project()
if(NOT CMAKE_TOOLCHAIN_FILE)
    if(DEFINED ENV{PS2DEV})
        set(CMAKE_TOOLCHAIN_FILE "$ENV{PS2DEV}/cmake/ps2dev.cmake" CACHE FILEPATH "Toolchain file")
    else()
        message(FATAL_ERROR "PS2DEV environment variable is not set. Please set it to your PS2DEV installation path.")
    endif()
endif()

project(ps2gl VERSION 1.0.0 LANGUAGES CXX C)

# Options
option(BUILD_TESTS "Build test projects" OFF)
option(BUILD_GLUT "Build GLUT library" ON)
option(BUILD_EXAMPLES "Build example programs" OFF)
option(DEBUG "Enable debug build" OFF)

# Set output library name
set(EE_LIB "libps2gl.a")

# Include directories - just this project's own headers. Every real
# dependency (ps2stuff's ps2s/*.h, core/common's tamtypes.h, and any
# other packages/{core,world}/*/include) is already on the default
# compile flags the toolchain file (ps2dev.cmake) sets up for every EE
# target - no PS2SDK-specific include_directories()/link_directories()
# needed here (ps2dev.cmake used to define a PS2SDK variable pointing
# at a flat legacy tree that doesn't exist post-migration).
include_directories(
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/vu1
)

# Compiler flags
if(DEBUG)
    add_compile_definitions(_DEBUG)
endif()

# Warning flags (matching Makefile)
set(WARNING_FLAGS
    -Wno-strict-aliasing
    -Wno-conversion-null
)

# VU0 code is broken so disable for now
add_compile_definitions(
    NO_VU0_VECTORS
    NO_ASM
)

add_compile_options(${WARNING_FLAGS})

# ============================================================================
# Source files
# ============================================================================
set(PS2GL_SOURCES
    src/base_renderer.cpp
    src/clear.cpp
    src/displaycontext.cpp
    src/dlgmanager.cpp
    src/dlist.cpp
    src/drawcontext.cpp
    src/gblock.cpp
    src/glcontext.cpp
    src/gmanager.cpp
    src/gsmemory.cpp
    src/immgmanager.cpp
    src/indexed_renderer.cpp
    src/inverse.cpp
    src/lighting.cpp
    src/linear_renderer.cpp
    src/material.cpp
    src/matrix.cpp
    src/metrics.cpp
    src/renderermanager.cpp
    src/texture.cpp
)

# ============================================================================
# VU1 Renderers
# ============================================================================
set(RENDERERS
    fast_nolights
    fast
    general_nospec_quad
    general_nospec_tri
    general_nospec
    general_pv_diff_quad
    general_pv_diff_tri
    general_pv_diff
    general_quad
    general_tri
    general
    indexed
    scei
)

# VU1 tools from the ps2build SDK: masp (tools), vcl (vcl) and dvp-as
# (tools). The build fails when one is missing, so that a library is
# never installed without its VU1 renderers.
find_program(MASP_TOOL masp HINTS "${PS2_SDK_ROOT}/tools")
find_program(VCL_TOOL vcl HINTS "${PS2_SDK_ROOT}/vcl")
find_program(DVP_AS_TOOL dvp-as HINTS "${PS2_SDK_ROOT}/tools")
foreach(_tool MASP_TOOL VCL_TOOL DVP_AS_TOOL)
    if(NOT ${_tool})
        message(FATAL_ERROR "${_tool} not found. Install the tools and vcl components of the ps2build SDK.")
    endif()
endforeach()

# Step 4 runs the C compiler as a preprocessor. Clang from the LLVM
# toolchain has no default target, so give it one.
set(VU1_CPP_FLAGS "")
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    set(VU1_CPP_FLAGS "--target=mips64r5900el-ps2-elf")
endif()

# VU1 preprocessing rules
# These implement the complex preprocessing pipeline from the Makefile:
# .vcl -> _pp1.vcl -> _pp2.vcl -> _pp3.vcl -> _pp4.vcl -> _vcl.vsm -> .vo

set(VU1_OBJECTS)
foreach(RENDERER ${RENDERERS})
    set(VCL_SOURCE "${CMAKE_SOURCE_DIR}/vu1/${RENDERER}.vcl")
    set(PP1_FILE "${CMAKE_BINARY_DIR}/vu1/${RENDERER}_pp1.vcl")
    set(PP2_FILE "${CMAKE_BINARY_DIR}/vu1/${RENDERER}_pp2.vcl")
    set(PP3_FILE "${CMAKE_BINARY_DIR}/vu1/${RENDERER}_pp3.vcl")
    set(PP4_FILE "${CMAKE_BINARY_DIR}/vu1/${RENDERER}_pp4.vcl")
    set(VSM_FILE "${CMAKE_BINARY_DIR}/vu1/${RENDERER}_vcl.vsm")
    set(VO_FILE "${CMAKE_BINARY_DIR}/vu1/${RENDERER}.vo")

    # Step 1: .vcl -> _pp1.vcl (remove #include, #define, fix .include paths)
    add_custom_command(
        OUTPUT ${PP1_FILE}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/vu1
        COMMAND ${CMAKE_COMMAND} -D INPUT=${VCL_SOURCE} -D OUTPUT=${PP1_FILE} -D STEP=pp1 -D SOURCE_DIR=${CMAKE_SOURCE_DIR} -P ${CMAKE_SOURCE_DIR}/cmake/preprocess_vu1.cmake
        DEPENDS ${VCL_SOURCE} ${CMAKE_SOURCE_DIR}/cmake/preprocess_vu1.cmake
        COMMENT "Preprocessing step 1: ${RENDERER}.vcl -> ${RENDERER}_pp1.vcl"
    )

    # Step 2: _pp1.vcl -> _pp2.vcl (masp)
    add_custom_command(
        OUTPUT ${PP2_FILE}
        COMMAND ${CMAKE_COMMAND} -D INPUT=${PP1_FILE} -D OUTPUT=${PP2_FILE} -D STEP=pp2 -D SOURCE_DIR=${CMAKE_SOURCE_DIR} -D GASP_TOOL=${MASP_TOOL} -P ${CMAKE_SOURCE_DIR}/cmake/preprocess_vu1.cmake
        DEPENDS ${PP1_FILE} ${CMAKE_SOURCE_DIR}/cmake/preprocess_vu1.cmake
        COMMENT "Preprocessing step 2: ${RENDERER}_pp1.vcl -> ${RENDERER}_pp2.vcl (masp)"
    )

    # Step 3: _pp2.vcl -> _pp3.vcl (array notation conversion)
    add_custom_command(
        OUTPUT ${PP3_FILE}
        COMMAND ${CMAKE_COMMAND} -D INPUT=${PP2_FILE} -D OUTPUT=${PP3_FILE} -D STEP=pp3 -P ${CMAKE_SOURCE_DIR}/cmake/preprocess_vu1.cmake
        DEPENDS ${PP2_FILE} ${CMAKE_SOURCE_DIR}/cmake/preprocess_vu1.cmake
        COMMENT "Preprocessing step 3: ${RENDERER}_pp2.vcl -> ${RENDERER}_pp3.vcl (array notation)"
    )

    # Step 4: _pp3.vcl -> _pp4.vcl (C preprocessor with memory layout)
    # Different preprocessing for indexed renderer
    if(RENDERER STREQUAL "indexed")
        add_custom_command(
            OUTPUT ${PP4_FILE}
            COMMAND ${CMAKE_COMMAND} -D INPUT=${PP3_FILE} -D OUTPUT=${PP4_FILE} -D STEP=pp4 -D SOURCE_DIR=${CMAKE_SOURCE_DIR} -D COMPILER=${CMAKE_C_COMPILER} -D "COMPILER_FLAGS=${VU1_CPP_FLAGS}" -D MEM_HEADER=${CMAKE_SOURCE_DIR}/vu1/vu1_mem_indexed.h -P ${CMAKE_SOURCE_DIR}/cmake/preprocess_vu1.cmake
            DEPENDS ${PP3_FILE} ${CMAKE_SOURCE_DIR}/vu1/vu1_mem_indexed.h ${CMAKE_SOURCE_DIR}/cmake/preprocess_vu1.cmake
            COMMENT "Preprocessing step 4: ${RENDERER}_pp3.vcl -> ${RENDERER}_pp4.vcl (indexed memory layout)"
        )
    else()
        add_custom_command(
            OUTPUT ${PP4_FILE}
            COMMAND ${CMAKE_COMMAND} -D INPUT=${PP3_FILE} -D OUTPUT=${PP4_FILE} -D STEP=pp4 -D SOURCE_DIR=${CMAKE_SOURCE_DIR} -D COMPILER=${CMAKE_C_COMPILER} -D "COMPILER_FLAGS=${VU1_CPP_FLAGS}" -D MEM_HEADER=${CMAKE_SOURCE_DIR}/vu1/vu1_mem_linear.h -P ${CMAKE_SOURCE_DIR}/cmake/preprocess_vu1.cmake
            DEPENDS ${PP3_FILE} ${CMAKE_SOURCE_DIR}/vu1/vu1_mem_linear.h ${CMAKE_SOURCE_DIR}/cmake/preprocess_vu1.cmake
            COMMENT "Preprocessing step 4: ${RENDERER}_pp3.vcl -> ${RENDERER}_pp4.vcl (linear memory layout)"
        )
    endif()

    # Step 5: _pp4.vcl -> _vcl.vsm (vcl)
    add_custom_command(
        OUTPUT ${VSM_FILE}
        COMMAND ${VCL_TOOL} -S -fpreprocessed -o ${VSM_FILE} ${PP4_FILE}
        DEPENDS ${PP4_FILE}
        COMMENT "VCL compilation: ${RENDERER}_pp4.vcl -> ${RENDERER}_vcl.vsm"
    )

    # Step 6: _vcl.vsm -> .vo (dvp assembler)
    add_custom_command(
        OUTPUT ${VO_FILE}
        COMMAND ${DVP_AS_TOOL} -o ${VO_FILE} ${VSM_FILE}
        DEPENDS ${VSM_FILE}
        COMMENT "DVP assembly: ${RENDERER}_vcl.vsm -> ${RENDERER}.vo"
    )

    # Mark the .vo file as an external object file so CMake includes it in the library
    set_source_files_properties(${VO_FILE} PROPERTIES
        EXTERNAL_OBJECT TRUE
        GENERATED TRUE
    )

    list(APPEND VU1_OBJECTS ${VO_FILE})
endforeach()

# Create a custom target that depends on all VU1 objects
# This ensures all .vo files are built before they're added to the library
if(VU1_OBJECTS)
    add_custom_target(vu1_objects ALL DEPENDS ${VU1_OBJECTS})
endif()

# ============================================================================
# VSM semantic-diff tests
# ============================================================================
# For each renderer with a Sony reference VSM in `vu1/sce_<X>_vcl.vsm`,
# add a CTest that compares its opcode histogram + label set against the
# vcl-produced `<build>/vu1/<X>_vcl.vsm`.  Used as a ratchet for the
# eventual dual-pipe scheduler / specialization work: tests that don't
# pass yet are marked WILL_FAIL so a renderer "going green" lights up
# instead of breaking the build.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    enable_testing()

    set(VSM_DIFF_SCRIPT ${CMAKE_SOURCE_DIR}/cmake/vsm_diff.py)

    foreach(RENDERER ${RENDERERS})
        set(SCE_VSM "${CMAKE_SOURCE_DIR}/vu1/sce_${RENDERER}_vcl.vsm")
        set(OVC_VSM "${CMAKE_BINARY_DIR}/vu1/${RENDERER}_vcl.vsm")

        if(NOT EXISTS "${SCE_VSM}")
            # No Sony reference for this renderer (e.g. scei.vcl ships its
            # own reference under a different name); skip silently.
            continue()
        endif()

        add_test(NAME vsm_diff_${RENDERER}
                 COMMAND ${Python3_EXECUTABLE} ${VSM_DIFF_SCRIPT}
                         ${SCE_VSM} ${OVC_VSM})
        # Building the vcl output is a prerequisite.  CTest doesn't
        # auto-build, so the user must run `cmake --build` first; the
        # FIXTURES_REQUIRED machinery would be overkill here.
        set_tests_properties(vsm_diff_${RENDERER} PROPERTIES
            # Today vcl produces neither pipe-paired nor multi-
            # specialised output, so the strict histogram check fails
            # for every renderer.  Mark them WILL_FAIL so a renderer
            # becoming equivalent shows up as XPASS instead of silently
            # breaking the build.  Drop this property per-renderer as
            # the scheduler / specialization work closes each one.
            WILL_FAIL TRUE
            LABELS "vsm-diff;known-failing"
        )
    endforeach()
endif()

# ============================================================================
# Build the library
# ============================================================================
add_library(ps2gl STATIC ${PS2GL_SOURCES})

set_target_properties(ps2gl PROPERTIES
    OUTPUT_NAME "ps2gl"
    ARCHIVE_OUTPUT_NAME "ps2gl"
)

target_include_directories(ps2gl PUBLIC
    $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

# Add VU1 objects to the library after it's created
# CMake doesn't handle .vo files well, so we manually add them with ar
if(VU1_OBJECTS)
    # Make ps2gl depend on the vu1_objects target
    add_dependencies(ps2gl vu1_objects)

    add_custom_command(TARGET ps2gl POST_BUILD
        COMMAND ${CMAKE_AR} qc $<TARGET_FILE:ps2gl> ${VU1_OBJECTS}
        COMMAND ${CMAKE_RANLIB} $<TARGET_FILE:ps2gl>
        COMMENT "Adding VU1 objects to library"
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
        VERBATIM
    )
endif()

# ============================================================================
# Install targets
# ============================================================================
# package.yaml - so ps2build's own package tooling (list_packages,
# describe_package, resolve_libs) can see this package like any other
# installed under packages/<tier>/<name>, even though it's built by
# CMake rather than "ps2build install".
install(
    FILES ${CMAKE_SOURCE_DIR}/package.yaml
    DESTINATION .
)

install(TARGETS ps2gl
    ARCHIVE DESTINATION lib
)

install(
    DIRECTORY ${CMAKE_SOURCE_DIR}/include/GL
    DESTINATION include
    FILES_MATCHING PATTERN "*.h"
)

install(
    DIRECTORY ${CMAKE_SOURCE_DIR}/include/ps2gl
    DESTINATION include
    FILES_MATCHING PATTERN "*.h"
)

# ============================================================================
# Include GLUT if enabled
# ============================================================================
if(BUILD_GLUT)
    add_subdirectory(glut)
endif()

# ============================================================================
# Include examples if enabled
# ============================================================================
if(BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()

# ============================================================================
# Include tests if enabled
# ============================================================================
if(BUILD_TESTS)
    add_subdirectory(tests)
endif()

# ============================================================================
# Print configuration summary
# ============================================================================
message(STATUS "")
message(STATUS "ps2gl configuration:")
message(STATUS "  Version: ${PROJECT_VERSION}")
message(STATUS "  Debug build: ${DEBUG}")
message(STATUS "  Build GLUT: ${BUILD_GLUT}")
message(STATUS "  Build examples: ${BUILD_EXAMPLES}")
message(STATUS "  Build tests: ${BUILD_TESTS}")
message(STATUS "  Output library: ${EE_LIB}")
message(STATUS "  Install prefix: ${CMAKE_INSTALL_PREFIX}")
message(STATUS "  VU0 vectors: DISABLED")
message(STATUS "  ASM optimizations: DISABLED")
message(STATUS "  VU1 renderers: ${RENDERERS}")
message(STATUS "")
