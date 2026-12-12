cmake_minimum_required(VERSION 3.28...4.5)

project(scapix VERSION 2.8.1 LANGUAGES CXX)

set(SCAPIX_BRIDGE "cpp" CACHE STRING "cpp, java, objc, python, js, cs")
option(SCAPIX_BUILD_TESTS "Build tests of SCAPIX_BRIDGE (if any)" ${PROJECT_IS_TOP_LEVEL})
message(STATUS "SCAPIX_BRIDGE: ${SCAPIX_BRIDGE}")

# Prebuilt scapix generator: released only when it changes, so it can be older than these sources.
# Minimum version generating code these sources support: raise it when they need newer generated code.
find_package(ScapixBin 2.8.0 REQUIRED)

# Compile only sources of the active bridge, show other bridges as headers.

file(GLOB_RECURSE sources CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/source/*)
set(compiled ${sources})
list(FILTER compiled INCLUDE REGEX "/source/scapix/bridge/${SCAPIX_BRIDGE}/.*\\.(cpp|mm)$")
set(inactive ${sources})
list(FILTER inactive INCLUDE REGEX "/source/scapix/bridge/")
list(FILTER inactive EXCLUDE REGEX "/source/scapix/bridge/${SCAPIX_BRIDGE}/")
set_source_files_properties(${inactive} PROPERTIES HEADER_FILE_ONLY TRUE)

if(compiled)
    add_library(scapix)
    set_target_properties(scapix PROPERTIES POSITION_INDEPENDENT_CODE ON)
    set(scope PUBLIC)
else()
    add_library(scapix INTERFACE)
    set(scope INTERFACE)
endif()

target_sources(scapix PRIVATE ${sources})
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/source PREFIX "source" FILES ${sources})

find_package(ScapixCore REQUIRED)
target_link_libraries(scapix ${scope} scapix::core)

if(SCAPIX_BRIDGE STREQUAL "java")
    find_package(ScapixJNI 2.8.7 REQUIRED)
    target_link_libraries(scapix ${scope} scapix::jni)
elseif(SCAPIX_BRIDGE STREQUAL "objc")
    target_compile_options(scapix ${scope} "-fobjc-arc")
    set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/source/scapix/bridge/objc/BridgeObject.mm PROPERTIES COMPILE_OPTIONS "-fno-objc-arc")
elseif(SCAPIX_BRIDGE STREQUAL "js")
    # Standard (not legacy) Wasm exception handling: exceptions cross the bridge in both directions.
    # Code catching exceptions must be compiled with the same options.
    set(exceptions -fwasm-exceptions -sWASM_LEGACY_EXCEPTIONS=0)
    target_compile_options(scapix ${scope} ${exceptions})
    target_link_options(scapix ${scope} ${exceptions} -lembind)
elseif(SCAPIX_BRIDGE STREQUAL "cs")
    # C# runtime: compiled by C# targets, see scapix_get_cs_sources().
    set(cs_sources ${sources})
    list(FILTER cs_sources INCLUDE REGEX "\\.cs$")
    set_target_properties(scapix PROPERTIES SCAPIX_BRIDGE_CS_SOURCES "${cs_sources}")
endif()

# Scapix parses with the standard from COMPILE_FEATURES, not CXX_STANDARD.

target_compile_features(scapix ${scope} cxx_std_20)
if(CMAKE_CXX_STANDARD AND CMAKE_CXX_STANDARD_REQUIRED)
    target_compile_features(scapix ${scope} cxx_std_${CMAKE_CXX_STANDARD})
endif()

target_include_directories(scapix ${scope} ${CMAKE_CURRENT_SOURCE_DIR}/source)
target_compile_definitions(scapix ${scope} SCAPIX_BRIDGE=${SCAPIX_BRIDGE} SCAPIX_BRIDGE_${SCAPIX_BRIDGE})

if(SCAPIX_BUILD_TESTS AND IS_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/tests/${SCAPIX_BRIDGE})
    enable_testing()
    add_subdirectory(tests)
endif()

function(_scapix_camel_case in out)
    string(REGEX MATCHALL "[^_]+" parts "${in}")
    set(res "")
    foreach(part IN LISTS parts)
        string(SUBSTRING "${part}" 0 1 first)
        string(SUBSTRING "${part}" 1 -1 rest)
        string(TOUPPER "${first}" first)
        string(APPEND res "${first}${rest}")
    endforeach()
    set(${out} "${res}" PARENT_SCOPE)
endfunction()

function(_scapix_output_name target out)
    get_target_property(name ${target} OUTPUT_NAME)
    if(NOT name)
        set(name ${target})
    endif()
    set(${out} "${name}" PARENT_SCOPE)
endfunction()

function(scapix_bridge_headers target domain)
    scapix_bridge(TARGET ${target} DOMAIN ${domain} HEADERS ${ARGN})
endfunction()

# Bridge C++ library to SCAPIX_BRIDGE language: generated code is compiled as part of the library.
#
# scapix_bridge(
#     TARGET <target>
#     DOMAIN <domain>
#     HEADERS <file>...
#     [IMPORT_TARGETS <target>...]
# )
#
# <target>  C++ library to bridge.
# <domain>  Like "com.example.chat", used as (prefix of) Java package, etc.
# <file>    Headers declaring entities to bridge, relative to top level source directory.

function(scapix_bridge)

cmake_parse_arguments(PARSE_ARGV 0 arg "" "TARGET;DOMAIN" "HEADERS;IMPORT_TARGETS")
set(target ${arg_TARGET})

if(SCAPIX_BRIDGE STREQUAL "cpp")
    target_link_libraries(${target} PUBLIC scapix)
    return()
endif()

set(bridge_headers)
foreach(header IN LISTS arg_HEADERS)
    cmake_path(ABSOLUTE_PATH header BASE_DIRECTORY "${CMAKE_SOURCE_DIR}" NORMALIZE)
    list(APPEND bridge_headers "${header}")
endforeach()

foreach(import_target IN LISTS arg_IMPORT_TARGETS)
    get_property(headers TARGET ${import_target} PROPERTY SCAPIX_BRIDGE_HEADERS)
    list(APPEND bridge_headers ${headers})
endforeach()
set_target_properties(${target} PROPERTIES SCAPIX_BRIDGE_HEADERS "${bridge_headers}")

set(gen "${CMAKE_SOURCE_DIR}/generated/bridge")
string(REPLACE "." "/" domain_path ${arg_DOMAIN})
string(REGEX MATCH "[^.]+$" project_name "${arg_DOMAIN}")
_scapix_camel_case(${project_name} project_name_camel)
_scapix_output_name(${target} output_name)

if(XCODE)
    # to do: could also generate objc-swift bridge header.
    get_target_property(target_binary_dir ${target} BINARY_DIR)
    get_target_property(scapix_binary_dir scapix BINARY_DIR)
    file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/scapix_${target}.xcconfig" @ONLY CONTENT [=[
// Generated by Scapix Language Bridge

HEADER_SEARCH_PATHS = $(inherited) "@gen@/objc" "@CMAKE_CURRENT_FUNCTION_LIST_DIR@/source"
OTHER_LDFLAGS = $(inherited) -l@output_name@ -lscapix -lc++
LIBRARY_SEARCH_PATHS = $(inherited) "@target_binary_dir@/$(CONFIGURATION)$(EFFECTIVE_PLATFORM_NAME)" "@scapix_binary_dir@/$(CONFIGURATION)$(EFFECTIVE_PLATFORM_NAME)"
]=])
endif()

# Startup code, calling export functions of all bridge headers (including imported ones).

set(params "")
set(args "")
set(indent "    ")
if(SCAPIX_BRIDGE STREQUAL "python")
    set(params "pybind11::module& m")
    set(args "m")
elseif(SCAPIX_BRIDGE STREQUAL "java")
    set(indent "\t\t")
endif()

set(decls "")
set(calls "")
foreach(header IN LISTS bridge_headers)
    cmake_path(GET header STEM LAST_ONLY name)
    string(APPEND decls "void scapix_${SCAPIX_BRIDGE}_export_${name}(${params});\n")
    string(APPEND calls "${indent}scapix_${SCAPIX_BRIDGE}_export_${name}(${args});\n")
endforeach()

set(startup_private)
set(startup_interface)

if(SCAPIX_BRIDGE STREQUAL "java")
    # Java sources of scapix-jni next to generated Java sources (Android: main.java.srcDirs += generated/bridge/java).
    # Copied at configure time: Android Gradle compiles Java before it builds native code.
    # CMAKE_CONFIGURE_DEPENDS: copied again when they change.

    get_target_property(scapix_jni_java_sources scapix::jni SCAPIX_JNI_JAVA_SOURCES)
    get_target_property(scapix_jni_java_source_dir scapix::jni SCAPIX_JNI_JAVA_SOURCE_DIR)

    foreach(file IN LISTS scapix_jni_java_sources)
        cmake_path(RELATIVE_PATH file BASE_DIRECTORY "${scapix_jni_java_source_dir}" OUTPUT_VARIABLE relative)
        cmake_path(GET relative PARENT_PATH relative_dir)
        file(COPY "${file}" DESTINATION "${gen}/java/${relative_dir}")
    endforeach()

    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${scapix_jni_java_sources})

    # JVM on macOS looks for native libs with .dylib extension
    if(APPLE)
        set_target_properties(${target} PROPERTIES SUFFIX ".dylib")
    endif()

    set(startup_private "${gen}/java/${project_name}.cpp")
    file(CONFIGURE OUTPUT "${startup_private}" @ONLY CONTENT [=[
// Generated by Scapix Language Bridge

#include <scapix/bridge/java/init.h>

@decls@
jint scapix_JNI_OnLoad(JavaVM* vm, void* reserved)
{
	return scapix::jni::on_load(vm, reserved, []
	{
@calls@	});
}

#ifndef SCAPIX_CUSTOM_JNI_ONLOAD

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM* vm, void* reserved)
{
	return scapix_JNI_OnLoad(vm, reserved);
}

#endif
]=])

    set(startup_interface "${gen}/java/${domain_path}/ScapixConfig.java")
    file(CONFIGURE OUTPUT "${startup_interface}" @ONLY CONTENT [=[
// Generated by Scapix Language Bridge

package @arg_DOMAIN@;

public class ScapixConfig
{
	public static void Init() {}
	static { System.loadLibrary("@output_name@"); }
}
]=])

elseif(SCAPIX_BRIDGE STREQUAL "python")
    set(PYBIND11_FINDPYTHON ON)
    find_package(pybind11 REQUIRED)
    target_link_libraries(${target} PRIVATE pybind11::module)
    pybind11_extension(${target})

    set(startup_private "${gen}/python/${project_name}.cpp")
    file(CONFIGURE OUTPUT "${startup_private}" @ONLY CONTENT [=[
// Generated by Scapix Language Bridge

#include <pybind11/pybind11.h>

@decls@
PYBIND11_MODULE(@output_name@, m)
{
    m.doc() = "@arg_DOMAIN@";
@calls@}
]=])

elseif(SCAPIX_BRIDGE STREQUAL "cs")
    set(startup_private "${gen}/cs/${project_name}.cpp")
    file(CONFIGURE OUTPUT "${startup_private}" @ONLY CONTENT [=[
// Generated by Scapix Language Bridge

#include <scapix/bridge/cs/init.h>

@decls@
extern "C" SCAPIX_EXPORT
const scapix::bridge::cs::api::cpp_api* SCAPIX_CALL ScapixInit(const scapix::bridge::cs::api::cs_api* funcs)
{
    auto ret = scapix::bridge::cs::api::init(funcs);

@calls@
    return ret;
}
]=])

    set(cs_imports "")
    set(cs_inits "")
    foreach(import_target IN LISTS arg_IMPORT_TARGETS)
        _scapix_output_name(${import_target} import_name)
        _scapix_camel_case(${import_name} import_name_camel)
        string(APPEND cs_imports "\n        [System.Runtime.InteropServices.DllImport(\"${import_name}\", EntryPoint = \"ScapixInit\")]\n"
                                 "        static extern System.IntPtr ${import_name_camel}Init(Scapix.Bridge.API.CsApi funcTable);\n")
        string(APPEND cs_inits "Scapix.Bridge.API.Init(${import_name_camel}Init); ")
    endforeach()

    set(startup_interface "${gen}/cs/${project_name_camel}.cs")
    file(CONFIGURE OUTPUT "${startup_interface}" @ONLY CONTENT [=[
// Generated by Scapix Language Bridge

namespace @project_name_camel@ {

    public static class ScapixConfig
    {
        [System.Runtime.InteropServices.DllImport("@output_name@")]
        static extern System.IntPtr ScapixInit(Scapix.Bridge.API.CsApi funcTable);
@cs_imports@
        static ScapixConfig() { Scapix.Bridge.API.Init(ScapixInit); @cs_inits@}
        public static void Init() {}
    }

} // namespace @project_name_camel@
]=])

endif()

target_link_libraries(${target} PUBLIC scapix)

target_sources(${target} PRIVATE ${startup_private})
set(all_generated ${startup_private} ${startup_interface})

# Generated Java or C# sources: target property SCAPIX_BRIDGE_JAVA_SOURCES or SCAPIX_BRIDGE_CS_SOURCES,
# see scapix_get_java_sources() and scapix_get_cs_sources().

set(interface_sources ${startup_interface})

# Bridge headers are parsed with the same options generated code (which includes the same headers) is compiled with.

set(clang_args)

if(MSVC)
    list(APPEND clang_args -D_ALLOW_COMPILER_AND_STL_VERSION_MISMATCH)
endif()

if(ANDROID)
    list(APPEND clang_args -DANDROID -target ${ANDROID_LLVM_TRIPLE} --sysroot ${ANDROID_TOOLCHAIN_ROOT}/sysroot)
elseif(APPLE)
    list(APPEND clang_args -arch arm64 --sysroot ${_CMAKE_OSX_SYSROOT_PATH})
elseif(EMSCRIPTEN)
    list(APPEND clang_args -DEMSCRIPTEN -target wasm32-unknown-emscripten --sysroot ${EMSCRIPTEN_SYSROOT} -iwithsysroot /include/compat)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND CMAKE_CXX_COMPILER_TARGET)
    list(APPEND clang_args -target ${CMAKE_CXX_COMPILER_TARGET})
endif()

set(features "$<TARGET_PROPERTY:${target},COMPILE_FEATURES>")
list(APPEND clang_args
    -xc++
    -std=$<IF:$<IN_LIST:cxx_std_26,${features}>,c++26,$<IF:$<IN_LIST:cxx_std_23,${features}>,c++23,c++20>>
    $<LIST:TRANSFORM,$<TARGET_PROPERTY:${target},INCLUDE_DIRECTORIES>,PREPEND,-I>
    $<LIST:TRANSFORM,$<TARGET_PROPERTY:${target},COMPILE_DEFINITIONS>,PREPEND,-D>
)

# Scapix generates code for all bridges from each header.

set(all_outputs)

foreach(header IN LISTS bridge_headers)
    cmake_path(GET header STEM LAST_ONLY name)
    _scapix_camel_case(${name} name_camel)

    set(private_java   "${gen}/java/${name}.cpp")
    set(interface_java "${gen}/java/${domain_path}/${name_camel}.java")
    set(private_objc   "${gen}/objc/${project_name}/bridge/${name_camel}.h" "${gen}/objc/${project_name}/bridge/${name_camel}.mm")
    set(private_python "${gen}/python/${name}.cpp")
    set(private_js     "${gen}/js/${name}.cpp")
    set(private_cs     "${gen}/cs/${name}.cpp")
    set(interface_cs   "${gen}/cs/${name_camel}.cs")
    set(outputs ${private_java} ${interface_java} ${private_objc} ${private_python} ${private_js} ${private_cs} ${interface_cs})

    # Generated code is compiled together with sources of <target>: options apply to generated sources only.

    set_property(SOURCE ${private_${SCAPIX_BRIDGE}} APPEND PROPERTY COMPILE_OPTIONS "$<$<COMPILE_LANG_AND_ID:CXX,MSVC>:/bigobj>")
    if(SCAPIX_BRIDGE STREQUAL "objc")
        set_property(SOURCE ${private_objc} APPEND PROPERTY COMPILE_OPTIONS "-Wno-objc-designated-initializers")
    endif()

    target_sources(${target} PRIVATE ${private_${SCAPIX_BRIDGE}})
    list(APPEND interface_sources ${interface_${SCAPIX_BRIDGE}})
    list(APPEND all_outputs ${outputs})

    cmake_path(RELATIVE_PATH header BASE_DIRECTORY "${CMAKE_SOURCE_DIR}" OUTPUT_VARIABLE header_relative)

    add_custom_command(
        OUTPUT ${outputs}
        COMMAND "$<TARGET_FILE:scapix::scapix>" -scapix-domain=${arg_DOMAIN} ${header} -- "${clang_args}"
        MAIN_DEPENDENCY ${header}
        IMPLICIT_DEPENDS CXX ${header}
        DEPENDS "$<TARGET_FILE:scapix::scapix>"
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        COMMENT "Scapix Bridge: ${header_relative}"
        COMMAND_EXPAND_LISTS
        VERBATIM
    )
endforeach()

if(SCAPIX_BRIDGE MATCHES "^(java|cs)$")
    string(TOUPPER ${SCAPIX_BRIDGE} bridge)
    set_target_properties(${target} PROPERTIES SCAPIX_BRIDGE_${bridge}_SOURCES "${interface_sources}")
endif()

list(APPEND all_generated ${all_outputs})
source_group(TREE ${CMAKE_SOURCE_DIR}/generated PREFIX "generated" FILES ${all_generated})

# When add_library() and scapix_bridge() are in different directories:
# add_custom_command: A target created in the same directory (CMakeLists.txt file) that specifies any output of the custom command as a source file is given a rule to generate the file using the command at build time.

add_custom_target(${target}_scapix_generated DEPENDS ${all_outputs})
add_dependencies(${target} ${target}_scapix_generated)

endfunction(scapix_bridge)

function(scapix_add_target target domain)
    if(EMSCRIPTEN)
        add_executable(${target})
    elseif(SCAPIX_BRIDGE MATCHES "^(java|python|cs)$")
        add_library(${target} SHARED)
    else()
        add_library(${target})
    endif()
    scapix_bridge_headers(${target} ${domain} ${ARGN})
endfunction(scapix_add_target)

# _scapix_get_bridge_sources(<bridge> <sources_var> <target>...)

function(_scapix_get_bridge_sources bridge out)
    set(function "scapix_get_${bridge}_sources()")
    if(NOT SCAPIX_BRIDGE STREQUAL bridge)
        message(FATAL_ERROR "${function}: requires SCAPIX_BRIDGE=${bridge}, not ${SCAPIX_BRIDGE}")
    endif()
    if(NOT ARGN)
        message(FATAL_ERROR "${function}: no bridged target")
    endif()
    string(TOUPPER ${bridge} bridge)
    set(all_sources)
    foreach(target IN LISTS ARGN)
        get_property(sources_set TARGET ${target} PROPERTY SCAPIX_BRIDGE_${bridge}_SOURCES SET)
        if(NOT sources_set)
            message(FATAL_ERROR "${function}: ${target} is not bridged, see scapix_bridge()")
        endif()
        get_target_property(sources ${target} SCAPIX_BRIDGE_${bridge}_SOURCES)
        list(APPEND all_sources ${sources})
    endforeach()
    set(${out} ${all_sources} PARENT_SCOPE)
endfunction()

# Gets Java sources of bridged <target>s, to compile with add_jar():
# generated Java sources and Java sources of scapix-jni (once, for any number of targets).
#
# scapix_get_java_sources(<sources_var> <target>... [PROGUARD_RULES <rules_var>])
#
# <rules_var>  R8 / ProGuard keep rules for these sources, to embed in the jar:
#
#     scapix_get_java_sources(lib_java_sources lib PROGUARD_RULES lib_proguard_rules)
#     add_jar(app
#         SOURCES ${app_java_sources} ${lib_java_sources}
#         RESOURCES NAMESPACE "META-INF/proguard" ${lib_proguard_rules}
#     )
#     add_dependencies(app lib)

function(scapix_get_java_sources out)
    cmake_parse_arguments(PARSE_ARGV 1 arg "" "PROGUARD_RULES" "")
    _scapix_get_bridge_sources(java sources ${arg_UNPARSED_ARGUMENTS})
    get_target_property(scapix_jni_java_sources scapix::jni SCAPIX_JNI_JAVA_SOURCES)
    set(${out} ${sources} ${scapix_jni_java_sources} PARENT_SCOPE)

    if(arg_PROGUARD_RULES)
        get_target_property(proguard_rules scapix::jni SCAPIX_JNI_PROGUARD_RULES)
        set(${arg_PROGUARD_RULES} ${proguard_rules} PARENT_SCOPE)
    endif()
endfunction()

# Gets C# sources of bridged <target>s, to compile with C# target:
# generated C# sources and C# runtime of Scapix (once, for any number of targets),
# organized in IDE folders of the calling directory.
#
# scapix_get_cs_sources(<sources_var> <target>...)
#
#     scapix_get_cs_sources(lib_cs_sources lib)
#     add_executable(app ${app_cs_sources} ${lib_cs_sources})
#     target_link_libraries(app PRIVATE lib)

function(scapix_get_cs_sources out)
    _scapix_get_bridge_sources(cs sources ${ARGN})
    get_target_property(runtime_sources scapix SCAPIX_BRIDGE_CS_SOURCES)
    set(${out} ${sources} ${runtime_sources} PARENT_SCOPE)

    # source_group() applies to targets in the calling directory.
    source_group(TREE "${CMAKE_SOURCE_DIR}/generated" PREFIX "generated" FILES ${sources})
    source_group(TREE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/source/scapix" PREFIX "scapix" FILES ${runtime_sources})
endfunction()
