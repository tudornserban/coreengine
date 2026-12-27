# CoreEngineWebHost.cmake
# Reusable CMake helper for building single-threaded Emscripten WebAssembly
# JSON host targets backed by platform/web/CoreEngineWebHost.h.
#
# Safe to include and call unconditionally on desktop/native builds: when
# EMSCRIPTEN is not set, coreengine_add_web_host() logs a status message and
# returns cleanly without creating targets or failing configure.

include_guard(GLOBAL)

function(coreengine_add_web_host target)
    if(NOT EMSCRIPTEN)
        message(STATUS "coreengine_add_web_host(${target}): skipping (not an Emscripten build)")
        return()
    endif()

    set(_one_value_args
        EMBED_DATA_DIR
        EMBED_MOUNT_PATH
        EXPORT_NAME
        INITIAL_MEMORY
    )
    set(_multi_value_args
        SOURCES
        LINK_LIBRARIES
        INCLUDE_DIRECTORIES
        COMPILE_DEFINITIONS
        EXTRA_LINK_FLAGS
    )
    cmake_parse_arguments(CE_WEB "" "${_one_value_args}" "${_multi_value_args}" ${ARGN})

    if(NOT CE_WEB_SOURCES)
        message(FATAL_ERROR "coreengine_add_web_host(${target}): SOURCES must not be empty")
    endif()

    if(NOT CE_WEB_EMBED_MOUNT_PATH)
        set(CE_WEB_EMBED_MOUNT_PATH "/data")
    endif()
    if(NOT CE_WEB_EXPORT_NAME)
        set(CE_WEB_EXPORT_NAME "CoreEngineHostModule")
    endif()
    if(NOT CE_WEB_INITIAL_MEMORY)
        set(CE_WEB_INITIAL_MEMORY "33554432")
    endif()

    add_executable(${target} ${CE_WEB_SOURCES})
    target_compile_features(${target} PRIVATE cxx_std_17)
    set_target_properties(${target} PROPERTIES SUFFIX ".js")

    if(CE_WEB_LINK_LIBRARIES)
        target_link_libraries(${target} PRIVATE ${CE_WEB_LINK_LIBRARIES})
    endif()
    if(CE_WEB_INCLUDE_DIRECTORIES)
        target_include_directories(${target} PRIVATE ${CE_WEB_INCLUDE_DIRECTORIES})
    endif()
    if(CE_WEB_COMPILE_DEFINITIONS)
        target_compile_definitions(${target} PRIVATE ${CE_WEB_COMPILE_DEFINITIONS})
    endif()

    # Single-threaded by default (do not pass -pthread or deprecated -sUSE_PTHREADS=0,
    # so zero SharedArrayBuffer / COOP / COEP headers are required on itch.io or static web hosts).
    set(_ce_web_link_options
        "-sMODULARIZE=1"
        "-sEXPORT_NAME=${CE_WEB_EXPORT_NAME}"
        "-sEXPORTED_FUNCTIONS=_coreengine_web_host_init,_coreengine_web_host_last_error,_coreengine_web_host_dispatch,_coreengine_web_host_reset,_malloc,_free"
        "-sEXPORTED_RUNTIME_METHODS=ccall,cwrap,UTF8ToString"
        "-sALLOW_MEMORY_GROWTH=1"
        "-sINITIAL_MEMORY=${CE_WEB_INITIAL_MEMORY}"
        "-sENVIRONMENT=web,worker,node"
        "-sNO_EXIT_RUNTIME=1"
    )

    if(CE_WEB_EMBED_DATA_DIR)
        if(NOT EXISTS "${CE_WEB_EMBED_DATA_DIR}")
            message(FATAL_ERROR
                "coreengine_add_web_host(${target}): EMBED_DATA_DIR does not exist: ${CE_WEB_EMBED_DATA_DIR}")
        endif()
        list(APPEND _ce_web_link_options
            "--embed-file"
            "${CE_WEB_EMBED_DATA_DIR}@${CE_WEB_EMBED_MOUNT_PATH}"
        )
    endif()

    if(CE_WEB_EXTRA_LINK_FLAGS)
        list(APPEND _ce_web_link_options ${CE_WEB_EXTRA_LINK_FLAGS})
    endif()

    target_link_options(${target} PRIVATE ${_ce_web_link_options})
endfunction()
