cmake_minimum_required(VERSION 3.11)
project(dxgpu)

set(DXGPU_SOURCES
	src/vulkanbuilders.cpp
	src/vulkandevice.cpp
	src/vulkaninstance.cpp
	src/vulkansurface.cpp
	src/vulkanswapchain.cpp
	src/vk_mem_alloc/vk_mem_alloc.cpp
	src/vk_mem_alloc/vk_mem_alloc.natvis
	src/volk/volk.c
	src/glslang/glslang/CInterface/glslang_c_interface.cpp
	src/glslang/glslang/GenericCodeGen/CodeGen.cpp
	src/glslang/glslang/GenericCodeGen/Link.cpp
	src/glslang/glslang/Include/arrays.h
	src/glslang/glslang/Include/BaseTypes.h
	src/glslang/glslang/Include/Common.h
	src/glslang/glslang/Include/ConstantUnion.h
	src/glslang/glslang/Include/glslang_c_interface.h
	src/glslang/glslang/Include/glslang_c_shader_types.h
	src/glslang/glslang/Include/InfoSink.h
	src/glslang/glslang/Include/InitializeGlobals.h
	src/glslang/glslang/Include/intermediate.h
	src/glslang/glslang/Include/PoolAlloc.h
	src/glslang/glslang/Include/ResourceLimits.h
	src/glslang/glslang/Include/ShHandle.h
	src/glslang/glslang/Include/SpirvIntrinsics.h
	src/glslang/glslang/Include/Types.h
	src/glslang/glslang/MachineIndependent/attribute.cpp
	src/glslang/glslang/MachineIndependent/attribute.h
	src/glslang/glslang/MachineIndependent/Constant.cpp
	src/glslang/glslang/MachineIndependent/glslang.y
	src/glslang/glslang/MachineIndependent/glslang_tab.cpp
	src/glslang/glslang/MachineIndependent/glslang_tab.cpp.h
	src/glslang/glslang/MachineIndependent/gl_types.h
	src/glslang/glslang/MachineIndependent/InfoSink.cpp
	src/glslang/glslang/MachineIndependent/Initialize.cpp
	src/glslang/glslang/MachineIndependent/Initialize.h
	src/glslang/glslang/MachineIndependent/Intermediate.cpp
	src/glslang/glslang/MachineIndependent/intermOut.cpp
	src/glslang/glslang/MachineIndependent/IntermTraverse.cpp
	src/glslang/glslang/MachineIndependent/iomapper.cpp
	src/glslang/glslang/MachineIndependent/iomapper.h
	src/glslang/glslang/MachineIndependent/limits.cpp
	src/glslang/glslang/MachineIndependent/linkValidate.cpp
	src/glslang/glslang/MachineIndependent/LiveTraverser.h
	src/glslang/glslang/MachineIndependent/localintermediate.h
	src/glslang/glslang/MachineIndependent/parseConst.cpp
	src/glslang/glslang/MachineIndependent/ParseContextBase.cpp
	src/glslang/glslang/MachineIndependent/ParseHelper.cpp
	src/glslang/glslang/MachineIndependent/ParseHelper.h
	src/glslang/glslang/MachineIndependent/parseVersions.h
	src/glslang/glslang/MachineIndependent/pch.h
	src/glslang/glslang/MachineIndependent/PoolAlloc.cpp
	src/glslang/glslang/MachineIndependent/preprocessor
	src/glslang/glslang/MachineIndependent/propagateNoContraction.cpp
	src/glslang/glslang/MachineIndependent/propagateNoContraction.h
	src/glslang/glslang/MachineIndependent/reflection.cpp
	src/glslang/glslang/MachineIndependent/reflection.h
	src/glslang/glslang/MachineIndependent/RemoveTree.cpp
	src/glslang/glslang/MachineIndependent/RemoveTree.h
	src/glslang/glslang/MachineIndependent/Scan.cpp
	src/glslang/glslang/MachineIndependent/Scan.h
	src/glslang/glslang/MachineIndependent/ScanContext.h
	src/glslang/glslang/MachineIndependent/ShaderLang.cpp
	src/glslang/glslang/MachineIndependent/span.h
	src/glslang/glslang/MachineIndependent/SpirvIntrinsics.cpp
	src/glslang/glslang/MachineIndependent/SymbolTable.cpp
	src/glslang/glslang/MachineIndependent/SymbolTable.h
	src/glslang/glslang/MachineIndependent/Versions.cpp
	src/glslang/glslang/MachineIndependent/Versions.h
	src/glslang/glslang/MachineIndependent/preprocessor/Pp.cpp
	src/glslang/glslang/MachineIndependent/preprocessor/PpAtom.cpp
	src/glslang/glslang/MachineIndependent/preprocessor/PpContext.cpp
	src/glslang/glslang/MachineIndependent/preprocessor/PpContext.h
	src/glslang/glslang/MachineIndependent/preprocessor/PpScanner.cpp
	src/glslang/glslang/MachineIndependent/preprocessor/PpTokens.cpp
	src/glslang/glslang/MachineIndependent/preprocessor/PpTokens.h
	src/glslang/glslang/OSDependent/osinclude.h
	src/glslang/glslang/Public/ResourceLimits.h
	src/glslang/glslang/Public/resource_limits_c.h
	src/glslang/glslang/Public/ShaderLang.h
	src/glslang/glslang/ResourceLimits/ResourceLimits.cpp
	src/glslang/glslang/ResourceLimits/resource_limits_c.cpp
	src/glslang/spirv/bitutils.h
	src/glslang/spirv/disassemble.cpp
	src/glslang/spirv/disassemble.h
	src/glslang/spirv/doc.cpp
	src/glslang/spirv/doc.h
	src/glslang/spirv/GLSL.ext.AMD.h
	src/glslang/spirv/GLSL.ext.ARM.h
	src/glslang/spirv/GLSL.ext.EXT.h
	src/glslang/spirv/GLSL.ext.KHR.h
	src/glslang/spirv/GLSL.ext.NV.h
	src/glslang/spirv/GLSL.ext.QCOM.h
	src/glslang/spirv/GLSL.std.450.h
	src/glslang/spirv/GlslangToSpv.cpp
	src/glslang/spirv/GlslangToSpv.h
	src/glslang/spirv/hex_float.h
	src/glslang/spirv/InReadableOrder.cpp
	src/glslang/spirv/Logger.cpp
	src/glslang/spirv/Logger.h
	src/glslang/spirv/NonSemanticDebugPrintf.h
	src/glslang/spirv/NonSemanticShaderDebugInfo100.h
	src/glslang/spirv/spirv.hpp
	src/glslang/spirv/SpvBuilder.cpp
	src/glslang/spirv/SpvBuilder.h
	src/glslang/spirv/spvIR.h
	src/glslang/spirv/SpvPostProcess.cpp
	src/glslang/spirv/SPVRemapper.cpp
	src/glslang/spirv/SPVRemapper.h
	src/glslang/spirv/SpvTools.cpp
	src/glslang/spirv/SpvTools.h
	src/glslang/spirv/CInterface/spirv_c_interface.cpp
)

set(DXGPU_INCLUDES
	include/dxgpu/vulkanbuilders.h
	include/dxgpu/vulkancompatibledevice.h
	include/dxgpu/vulkandevice.h
	include/dxgpu/vulkaninstance.h
	include/dxgpu/vulkanobjects.h
	include/dxgpu/vulkansurface.h
	include/dxgpu/vulkanswapchain.h
	include/dxgpu/volk/volk.h
	include/dxgpu/vk_mem_alloc/vk_mem_alloc.h
)

set(DXGPU_WIN32_SOURCES
	src/glslang/glslang/OSDependent/Windows/ossource.cpp
)

set(DXGPU_UNIX_SOURCES
	src/glslang/glslang/OSDependent/Unix/ossource.cpp
)

set(VULKAN_INCLUDES
	include/vulkan/vk_enum_string_helper.h
	include/vulkan/vk_icd.h
	include/vulkan/vk_layer.h
	include/vulkan/vk_layer_dispatch_table.h
	include/vulkan/vk_platform.h
	include/vulkan/vk_sdk_platform.h
	include/vulkan/vulkan.h
	include/vulkan/vulkan_android.h
	include/vulkan/vulkan_beta.h
	include/vulkan/vulkan_core.h
	include/vulkan/vulkan_directfb.h
	include/vulkan/vulkan_fuchsia.h
	include/vulkan/vulkan_ggp.h
	include/vulkan/vulkan_ios.h
	include/vulkan/vulkan_macos.h
	include/vulkan/vulkan_metal.h
	include/vulkan/vulkan_mir.h
	include/vulkan/vulkan_screen.h
	include/vulkan/vulkan_vi.h
	include/vulkan/vulkan_wayland.h
	include/vulkan/vulkan_win32.h
	include/vulkan/vulkan_xcb.h
	include/vulkan/vulkan_xlib.h
	include/vulkan/vulkan_xlib_xrandr.h
)

source_group("src" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/.+")
source_group("src\\glslang" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/glslang/.+")
source_group("src\\glslang\\glslang" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/glslang/glslang/.+")
source_group("src\\glslang\\glslang\\CInterface" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/glslang/glslang/CInterface/.+")
source_group("src\\glslang\\glslang\\GenericCodeGen" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/glslang/glslang/GenericCodeGen/.+")
source_group("src\\glslang\\glslang\\Include" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/glslang/glslang/Include/.+")
source_group("src\\glslang\\glslang\\MachineIndependent" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/glslang/glslang/MachineIndependent/.+")
source_group("src\\glslang\\glslang\\MachineIndependent\\preprocessor" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/glslang/glslang/MachineIndependent/preprocessor/.+")
source_group("src\\glslang\\glslang\\OSDependent" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/glslang/glslang/OSDependent/.+")
source_group("src\\glslang\\glslang\\OSDependent\\Unix" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/glslang/glslang/OSDependent/Unix/.+")
source_group("src\\glslang\\glslang\\OSDependent\\Web" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/glslang/glslang/OSDependent/Web/.+")
source_group("src\\glslang\\glslang\\OSDependent\\Windows" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/glslang/glslang/OSDependent/Windows/.+")
source_group("src\\glslang\\glslang\\Public" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/glslang/glslang/Public/.+")
source_group("src\\glslang\\glslang\\ResourceLimits" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/glslang/glslang/ResourceLimits/.+")
source_group("src\\glslang\\spirv" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/glslang/spirv/.+")
source_group("src\\glslang\\spirv\\CInterface" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/glslang/spirv/CInterface/.+")
source_group("src\\vk_mem_alloc" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/vk_mem_alloc/.+")
source_group("src\\volk" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/src/volk/.+")
source_group("include" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/include/dxgpu/.+")
source_group("include\\vk_mem_alloc" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/include/dxgpu/vk_mem_alloc/.+")
source_group("include\\volk" REGULAR_EXPRESSION "${CMAKE_CURRENT_SOURCE_DIR}/include/dxgpu/volk/.+")

include_directories(include include/dxgpu src)

if(WIN32)
	set(DXGPU_SOURCES ${DXGPU_SOURCES} ${DXGPU_WIN32_SOURCES})
	add_definitions(-DUNICODE -D_UNICODE)
elseif(XSDK)
	# The Xbox 360: no dynamic loader; its Vulkan is vulkan4xenon, a static
	# library the port builds (its entry points renamed v4x_vk*, which volk
	# starts from, src/volk/volk.c).
	find_library(VULKAN4XENON_LIBRARY vulkan4xenon)
	if(NOT VULKAN4XENON_LIBRARY)
		message(FATAL_ERROR "no vulkan4xenon library: Port Ex Machina's scripts/dx.sh deps xbox360 builds it")
	endif()
	set(DXGPU_LIBS ${VULKAN4XENON_LIBRARY})
	add_definitions(-DUNIX -D_UNIX)
else()
	set(DXGPU_SOURCES ${DXGPU_SOURCES} ${DXGPU_UNIX_SOURCES})
	set(DXGPU_LIBS ${CMAKE_DL_LIBS} -ldl)
	add_definitions(-DUNIX -D_UNIX)
	add_link_options(-pthread)
endif()

if(MSVC)
	# Use all cores for compilation
	set(CMAKE_CXX_FLAGS "/MP ${CMAKE_CXX_FLAGS}")

	# Ignore warnings in third party code
	#set_source_files_properties(${DXGPU_SOURCES} PROPERTIES COMPILE_FLAGS "/wd4244 /wd4267 /wd4005 /wd4018 -D_CRT_SECURE_NO_WARNINGS")
endif()

# GCC 13 takes std::vector<bool>::reserve in glslang's spvIR.h, inlined into
# GlslangToSpv.cpp, for a buffer overflow: a false positive that the newer
# GCCs do not report (linux-x86_64's SDK is a GCC 13).
if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 14)
	set_source_files_properties(src/glslang/spirv/GlslangToSpv.cpp PROPERTIES COMPILE_OPTIONS -Wno-stringop-overflow)
endif()

add_library(dxgpu STATIC ${DXGPU_SOURCES} ${DXGPU_INCLUDES} ${VULKAN_INCLUDES})
# Its own sources at the engine's warnings (CXX_WARNING_FLAGS); glslang's and
# VMA's, third-party, at the compilers' defaults
if(CXX_WARNING_FLAGS)
	set(DXGPU_OWN_SOURCES ${DXGPU_SOURCES})
	list(FILTER DXGPU_OWN_SOURCES EXCLUDE REGEX "src/glslang/|src/vk_mem_alloc/")
	set_property(SOURCE ${DXGPU_OWN_SOURCES} APPEND PROPERTY COMPILE_OPTIONS ${CXX_WARNING_FLAGS})
endif()
target_link_libraries(dxgpu ${DXGPU_LIBS})
set_target_properties(dxgpu PROPERTIES CXX_STANDARD 17)
