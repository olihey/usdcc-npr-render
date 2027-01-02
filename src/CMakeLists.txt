# The line pipeline: edges, visibility, rasterizing. No Hydra headers here.
set(_usdcc_npr_style_sources
    core/styleBackend.cpp
    core/styleCpu.cpp
    core/styleEdge.cpp
    core/styleFrame.cpp
    core/styleImage.cpp
    core/styleMix.cpp
    core/styleProgram.cpp
)
if(APPLE)
    list(APPEND _usdcc_npr_style_sources
        core/styleMetal.mm
    )
endif()
if(USDCC_NPR_ENABLE_CUDA)
    list(APPEND _usdcc_npr_style_sources core/styleCuda.cpp)
endif()

add_library(usdcc_npr_core STATIC
    core/boxtree.cpp
    core/clearMap.cpp
    core/colorMap.cpp
    core/cutOut.cpp
    core/curvature.cpp
    core/curve.cpp
    core/hand.cpp
    core/intersection.cpp
    core/lens.cpp
    core/mesh.cpp
    core/mirror.cpp
    core/motionLines.cpp
    core/outline.cpp
    core/overlap.cpp
    core/polygon.cpp
    core/paint.cpp
    core/paintOver.cpp
    core/pigments.cpp
    core/pencil.cpp
    core/pixelPalette.cpp
    core/places.cpp
    core/ribbon.cpp
    core/scene.cpp
    core/smudge.cpp
    core/feather.cpp
    core/spray.cpp
    core/shadows.cpp
    core/shapes.cpp
    core/visibility.cpp
    core/volumeForms.cpp
    core/volumeMarks.cpp
    core/volumePaint.cpp
    core/style.cpp
    core/subdivision.cpp
    core/surface.cpp
    core/surfaceMarks.cpp
    core/dotPattern.cpp
    core/surfaceTone.cpp
    core/cutPaper.cpp
    core/toneMap.cpp
    core/hair.cpp
    core/hairFlow.cpp
    core/locks.cpp
    core/hiding.cpp
    core/strandLines.cpp
    core/strands.cpp
    core/tufts.cpp
    core/stroke.cpp
    core/rasterizer.cpp
    core/refinement.cpp
    core/round.cpp
    core/svg.cpp
    core/weight.cpp
    core/renderer.cpp
    core/wash.cpp
    ${_usdcc_npr_style_sources}
)
target_include_directories(usdcc_npr_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_include_directories(usdcc_npr_core SYSTEM PUBLIC "${USDCC_NPR_EMBREE_INCLUDE}")
target_link_libraries(usdcc_npr_core PUBLIC gf vt sdf tf work pxOsd hio "${USDCC_NPR_EMBREE_LIBRARY}")
set_target_properties(usdcc_npr_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(usdcc_npr_core PRIVATE USDCC_NPR_EXEMPLARS_DIR="${PROJECT_SOURCE_DIR}/exemplars")
# The kernels of the full-frame styles are C++ here. A multiplication and an addition made one would round differently,
# and metalAsCpp.h has to know how they round.
if(NOT MSVC)
    set_property(SOURCE core/styleCpu.cpp APPEND PROPERTY COMPILE_OPTIONS -ffp-contract=off)
endif()

if(APPLE)
    set_source_files_properties(core/styleMetal.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
    target_link_libraries(usdcc_npr_core PUBLIC
        "-framework Metal"
        "-framework Foundation"
    )
    set(_usdcc_npr_metal_src "${CMAKE_CURRENT_SOURCE_DIR}/core/styleKernels.metal")
    set(_usdcc_npr_stylit_metal_src "${CMAKE_CURRENT_SOURCE_DIR}/core/stylitKernels.metal")
    set(_usdcc_npr_metallib "${USDCC_NPR_PLUGIN_DIR}/hdUsdccNpr/resources/usdcc_npr_style.metallib")
    target_compile_definitions(usdcc_npr_core PRIVATE
        USDCC_NPR_STYLE_METAL_SOURCE_PATH="${_usdcc_npr_metal_src}"
        USDCC_NPR_STYLE_METALLIB_PATH="${_usdcc_npr_metallib}"
    )

    execute_process(COMMAND xcrun --no-cache -sdk macosx -f metal OUTPUT_VARIABLE USDCC_NPR_METAL
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(COMMAND xcrun --no-cache -sdk macosx -f metallib OUTPUT_VARIABLE USDCC_NPR_METALLIB_TOOL
                    OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(USDCC_NPR_METAL AND USDCC_NPR_METALLIB_TOOL)
        set(_usdcc_npr_air "${CMAKE_CURRENT_BINARY_DIR}/styleKernels.air")
        set(_usdcc_npr_stylit_air "${CMAKE_CURRENT_BINARY_DIR}/stylitKernels.air")
        add_custom_command(
            OUTPUT "${_usdcc_npr_metallib}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${USDCC_NPR_PLUGIN_DIR}/hdUsdccNpr/resources"
            COMMAND "${USDCC_NPR_METAL}" -c "${_usdcc_npr_metal_src}" -o "${_usdcc_npr_air}" -Wall -Werror
            COMMAND "${USDCC_NPR_METAL}" -c "${_usdcc_npr_stylit_metal_src}" -o "${_usdcc_npr_stylit_air}" -Wall -Werror
            COMMAND "${USDCC_NPR_METALLIB_TOOL}" "${_usdcc_npr_air}" "${_usdcc_npr_stylit_air}" -o "${_usdcc_npr_metallib}"
            DEPENDS "${_usdcc_npr_metal_src}" "${_usdcc_npr_stylit_metal_src}"
            COMMENT "Compiling Metal stylization kernels (usdcc_npr_style.metallib)"
            VERBATIM
        )
        add_custom_target(usdcc_npr_style_metallib ALL DEPENDS "${_usdcc_npr_metallib}")
        add_dependencies(usdcc_npr_core usdcc_npr_style_metallib)
        install(FILES "${_usdcc_npr_metallib}" DESTINATION plugin/usd/hdUsdccNpr/resources)
    endif()
    install(FILES "${_usdcc_npr_metal_src}" "${_usdcc_npr_stylit_metal_src}" DESTINATION plugin/usd/hdUsdccNpr/resources)
endif()

if(USDCC_NPR_ENABLE_CUDA)
    # The same kernels as PTX, where Metal has its metallib. The driver is not linked but loaded where there is one.
    set(_usdcc_npr_ptx "${USDCC_NPR_PLUGIN_DIR}/hdUsdccNpr/resources/usdcc_npr_style.ptx")
    usdcc_npr_cuda_compile("${CMAKE_CURRENT_SOURCE_DIR}/core/styleKernels.cu" "${_usdcc_npr_ptx}")
    add_custom_target(usdcc_npr_style_ptx ALL DEPENDS "${_usdcc_npr_ptx}")
    add_dependencies(usdcc_npr_core usdcc_npr_style_ptx)
    target_include_directories(usdcc_npr_core SYSTEM PRIVATE ${CUDAToolkit_INCLUDE_DIRS})
    target_link_libraries(usdcc_npr_core PUBLIC ${CMAKE_DL_LIBS})
    string(REPLACE "compute_" "" _usdcc_npr_cuda_arch "${USDCC_NPR_CUDA_ARCH}")
    target_compile_definitions(usdcc_npr_core PRIVATE USDCC_NPR_WITH_CUDA
        USDCC_NPR_CUDA_ARCH=${_usdcc_npr_cuda_arch} USDCC_NPR_STYLE_PTX_PATH="${_usdcc_npr_ptx}")
    install(FILES "${_usdcc_npr_ptx}" DESTINATION plugin/usd/hdUsdccNpr/resources)
endif()

# The Hydra render delegate, a USD plugin.
add_library(hdUsdccNpr SHARED
    hydra/rendererPlugin.cpp
    hydra/renderDelegate.cpp
    hydra/renderPass.cpp
    hydra/renderBuffer.cpp
    hydra/renderJob.cpp
    hydra/renderSettings.cpp
    hydra/renderProducts.cpp
    hydra/baseRenderer.cpp
    hydra/curves.cpp
    hydra/frameStyle.cpp
    hydra/material.cpp
    hydra/mesh.cpp
    hydra/instancer.cpp
    hydra/implicitSurfaceSceneIndexPlugin.cpp
    hydra/lineStyle.cpp
    hydra/points.cpp
    hydra/strandColor.cpp
    hydra/lineStyleAdapter.cpp
    hydra/lineStyleSceneIndexPlugin.cpp
    hydra/texture.cpp
)
target_link_libraries(hdUsdccNpr PRIVATE usdcc_npr_core ar hd hdsi hf hio js cameraUtil pxOsd plug usd usdImaging)
# Volumes, if this OpenUSD was built with OpenVDB.
if(TARGET hioOpenVDB)
    find_library(USDCC_NPR_OPENVDB_LIBRARY NAMES openvdb HINTS "${USDCC_NPR_PXR_ROOT}/lib" REQUIRED)
    message(STATUS "usdcc-npr-render: OpenVDB from ${USDCC_NPR_OPENVDB_LIBRARY}")
    # The target has the paths of the machine that built OpenUSD, which need not be this one.
    set_target_properties(hioOpenVDB PROPERTIES
        INTERFACE_INCLUDE_DIRECTORIES "${USDCC_NPR_PXR_ROOT}/include"
        INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${USDCC_NPR_PXR_ROOT}/include"
        INTERFACE_LINK_LIBRARIES "ar;gf;hio;tf;usd;${USDCC_NPR_OPENVDB_LIBRARY}"
        INTERFACE_COMPILE_DEFINITIONS "$<$<PLATFORM_ID:Windows>:OPENVDB_DLL>"
    )
    target_sources(hdUsdccNpr PRIVATE hydra/vdb.cpp hydra/volume.cpp hydra/volumeMaterial.cpp)
    target_link_libraries(hdUsdccNpr PRIVATE hioOpenVDB work)
    target_compile_definitions(hdUsdccNpr PRIVATE USDCC_NPR_WITH_OPENVDB)
else()
    message(STATUS "usdcc-npr-render: this OpenUSD has no OpenVDB, so volumes are not drawn")
endif()
# Installed in an OpenUSD install's plugin/usd, OpenUSD's libraries are in the install's lib. (On
# macOS usdcc's pack writes the relative path itself.)
set(_usdcc_npr_install_rpath "${USDCC_NPR_PXR_ROOT}/lib")
if(UNIX AND NOT APPLE)
    set(_usdcc_npr_install_rpath "$ORIGIN/../../lib")
endif()
# A DLL is a runtime artifact on Windows; its import library is of no use beside the plugin. The
# generator expressions keep Visual Studio from adding a folder for each configuration.
set_target_properties(hdUsdccNpr PROPERTIES
    PREFIX ""
    LIBRARY_OUTPUT_DIRECTORY "$<1:${USDCC_NPR_PLUGIN_DIR}>"
    RUNTIME_OUTPUT_DIRECTORY "$<1:${USDCC_NPR_PLUGIN_DIR}>"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    INSTALL_RPATH "${_usdcc_npr_install_rpath}"
    BUILD_RPATH "${USDCC_NPR_PXR_ROOT}/lib"
)
# USD's plugin registration (TF_REGISTRY_FUNCTION) needs the module name.
target_compile_definitions(hdUsdccNpr PRIVATE MFB_PACKAGE_NAME=hdUsdccNpr MFB_ALT_PACKAGE_NAME=hdUsdccNpr
    MFB_PACKAGE_MODULE=HdUsdccNpr)

# Relative to the plugin root, which is the resources folder's parent.
set(PLUG_INFO_LIBRARY_PATH "../hdUsdccNpr${CMAKE_SHARED_LIBRARY_SUFFIX}")
configure_file(hydra/plugInfo.json.in "${USDCC_NPR_PLUGIN_DIR}/hdUsdccNpr/resources/plugInfo.json" @ONLY)
# How usdcc lays out the settings. It finds the file in a pack by this name.
configure_file(hydra/rendererHints.json "${USDCC_NPR_PLUGIN_DIR}/hdUsdccNpr/resources/rendererHints.json" COPYONLY)
# USD reads <dir>/plugInfo.json for every folder on PXR_PLUGINPATH_NAME; this one only points
# at the plugin's own. It is not installed: an OpenUSD install's plugin/usd has its own.
file(WRITE "${USDCC_NPR_PLUGIN_DIR}/plugInfo.json" "{ \"Includes\": [ \"*/resources/\" ] }\n")

install(TARGETS hdUsdccNpr LIBRARY DESTINATION plugin/usd RUNTIME DESTINATION plugin/usd)
install(FILES "${USDCC_NPR_PLUGIN_DIR}/hdUsdccNpr/resources/plugInfo.json" hydra/rendererHints.json
        DESTINATION plugin/usd/hdUsdccNpr/resources)

# Smear frames for every renderer: a scene index filter in a USD plugin of its own. A machine that only renders
# surfaces can have it alone, so it does not link the delegate.
add_library(usdccSmear SHARED
    smear/figures.cpp
    smear/motionAdapter.cpp
    smear/smearSceneIndexPlugin.cpp
)
target_include_directories(usdccSmear PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(usdccSmear PRIVATE hd hdsi usd usdImaging work)
set_target_properties(usdccSmear PROPERTIES
    PREFIX ""
    LIBRARY_OUTPUT_DIRECTORY "$<1:${USDCC_NPR_PLUGIN_DIR}>"
    RUNTIME_OUTPUT_DIRECTORY "$<1:${USDCC_NPR_PLUGIN_DIR}>"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    INSTALL_RPATH "${_usdcc_npr_install_rpath}"
    BUILD_RPATH "${USDCC_NPR_PXR_ROOT}/lib"
)
target_compile_definitions(usdccSmear PRIVATE MFB_PACKAGE_NAME=usdccSmear MFB_ALT_PACKAGE_NAME=usdccSmear
    MFB_PACKAGE_MODULE=UsdccSmear)
set(PLUG_INFO_LIBRARY_PATH "../usdccSmear${CMAKE_SHARED_LIBRARY_SUFFIX}")
configure_file(smear/plugInfo.json.in "${USDCC_NPR_PLUGIN_DIR}/usdccSmear/resources/plugInfo.json" @ONLY)
install(TARGETS usdccSmear LIBRARY DESTINATION plugin/usd RUNTIME DESTINATION plugin/usd)
install(FILES "${USDCC_NPR_PLUGIN_DIR}/usdccSmear/resources/plugInfo.json"
        DESTINATION plugin/usd/usdccSmear/resources)

# Schemas for what the delegate reads, so that a host can list it: a plugin of its own, without a library. The
# delegate works without it. tools/generate_schemas.py makes the first two files from the third.
set(_usdcc_npr_schemas "${PROJECT_SOURCE_DIR}/schemas")
foreach(file plugInfo.json generatedSchema.usda usdccNpr/schema.usda)
    configure_file("${_usdcc_npr_schemas}/${file}" "${USDCC_NPR_PLUGIN_DIR}/usdccNpr/resources/${file}" COPYONLY)
endforeach()
install(FILES "${_usdcc_npr_schemas}/plugInfo.json" "${_usdcc_npr_schemas}/generatedSchema.usda"
        DESTINATION plugin/usd/usdccNpr/resources)
install(FILES "${_usdcc_npr_schemas}/usdccNpr/schema.usda" DESTINATION plugin/usd/usdccNpr/resources/usdccNpr)
# Line styles to reference in a stage.
install(DIRECTORY "${PROJECT_SOURCE_DIR}/styles" DESTINATION plugin/usd/hdUsdccNpr/resources)
# StyLit painted exemplar spheres (copied to build plugin resources and installed).
file(COPY "${PROJECT_SOURCE_DIR}/exemplars" DESTINATION "${USDCC_NPR_PLUGIN_DIR}/hdUsdccNpr/resources")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/exemplars" DESTINATION plugin/usd/hdUsdccNpr/resources)
# The Line Styles panel, a plugin of usdcc's and not of USD's. usdcc makes it the Python part of the pack.
install(DIRECTORY "${PROJECT_SOURCE_DIR}/usdcc/line_styles" DESTINATION plugin/usdcc
        PATTERN "__pycache__" EXCLUDE PATTERN ".DS_Store" EXCLUDE)
