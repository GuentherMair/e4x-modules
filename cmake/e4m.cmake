# Shared CMake helpers of e4x-modules. Include from every component
# CMakeLists.txt; must stay safe in IDF's script-mode early expansion.
# E4M_ROOT is this repository; the project's own files are found through
# PROJECT_DIR.
get_filename_component(E4M_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

# Warnings-as-errors apply to our C++ only; vendored C is left alone.
macro(e4m_warnings)
    if(TARGET ${COMPONENT_LIB})
        get_target_property(_e4m_type ${COMPONENT_LIB} TYPE)
        if(NOT _e4m_type STREQUAL "INTERFACE_LIBRARY")
            target_compile_options(${COMPONENT_LIB} PRIVATE
                $<$<COMPILE_LANGUAGE:CXX>:-std=c++17>
                $<$<COMPILE_LANGUAGE:CXX>:-Wall>
                $<$<COMPILE_LANGUAGE:CXX>:-Wextra>
                $<$<COMPILE_LANGUAGE:CXX>:-Werror>)
        endif()
    endif()
endmacro()

# Registers core/*.cpp + src/*.cpp; public headers live in include/.
macro(e4m_component)
    cmake_parse_arguments(E4M "" "" "REQUIRES;PRIV_REQUIRES" ${ARGN})
    # Early expansion runs in script mode: no CONFIGURE_DEPENDS, no sources.
    if(CMAKE_SCRIPT_MODE_FILE)
        set(E4M_SRCS "")
    else()
        file(GLOB E4M_SRCS CONFIGURE_DEPENDS
            "${COMPONENT_DIR}/core/*.cpp" "${COMPONENT_DIR}/src/*.cpp")
    endif()
    set(E4M_PRIV_DIRS "")
    foreach(dir core src)
        if(IS_DIRECTORY "${COMPONENT_DIR}/${dir}")
            list(APPEND E4M_PRIV_DIRS ${dir})
        endif()
    endforeach()
    idf_component_register(
        SRCS ${E4M_SRCS}
        INCLUDE_DIRS include
        PRIV_INCLUDE_DIRS ${E4M_PRIV_DIRS}
        REQUIRES ${E4M_REQUIRES}
        PRIV_REQUIRES ${E4M_PRIV_REQUIRES})
    e4m_warnings()
endmacro()

# Compiles the web UI of the firmware project into `lib`: the core in web/
# here plus the project's web/, one language (custom_ui_lang, E4M_UI_LANG).
function(e4m_embed_web lib)
    idf_build_get_property(py PYTHON)
    idf_build_get_property(project PROJECT_DIR)
    if(NOT py)
        set(py python3)
    endif()
    set(out_dir ${project}/build/web)
    set(blob_cpp ${out_dir}/web_blob.cpp)
    set(lang_args "")
    if(E4M_UI_LANG)
        set(lang_args --lang ${E4M_UI_LANG})
    endif()
    file(GLOB_RECURSE web_files CONFIGURE_DEPENDS ${project}/web/*
         ${E4M_ROOT}/web/*)
    add_custom_command(
        OUTPUT ${blob_cpp}
        COMMAND ${py} ${E4M_ROOT}/tools/build_web.py ${lang_args}
                --out ${out_dir} --pack ${out_dir}/web.bin
                --pack-cpp ${blob_cpp}
        WORKING_DIRECTORY ${project}
        DEPENDS ${web_files} ${E4M_ROOT}/tools/build_web.py
        COMMENT "Building the web UI"
        VERBATIM)
    target_sources(${lib} PRIVATE ${blob_cpp})
endfunction()
