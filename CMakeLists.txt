cmake_minimum_required(VERSION 3.20)

project(SampMySQLPlus
    VERSION 1.2.0
    DESCRIPTION "Modern 32-bit MySQL/MariaDB plugin and component for SA-MP and open.mp"
    LANGUAGES C CXX
)

option(MYSQLPLUS_BUILD_PLUGIN        "Build SA-MP/open.mp mysql plugin/component" ON)
option(MYSQLPLUS_STATIC_CRT          "Link MSVC C/C++ runtime statically (/MT)" ON)
option(MYSQLPLUS_WARNINGS_AS_ERRORS  "Treat compiler warnings as errors on SA-MP-MySQL-Plus targets" OFF)

if(MYSQLPLUS_BUILD_PLUGIN AND NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
    message(FATAL_ERROR
        "SA-MP-MySQL-Plus strictly targets 32-bit x86 (Windows Win32 and Linux -m32) to match "
        "SA-MP and open.mp server architectures.")
endif()

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC AND MYSQLPLUS_STATIC_CRT)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

if(MSVC)
    add_compile_options(/permissive- /utf-8 /MP /external:anglebrackets /external:W0)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX WIN32_LEAN_AND_MEAN)
else()
    add_compile_options(-fPIC)
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/entry/Version.hpp.in"
    "${CMAKE_BINARY_DIR}/generated/include/mysqlplus/Version.hpp"
    @ONLY
)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/entry/VersionRc.h.in"
    "${CMAKE_BINARY_DIR}/generated/include/mysqlplus/VersionRc.h"
    @ONLY
)
configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/entry/mysql.rc.in"
    "${CMAKE_BINARY_DIR}/generated/mysql.rc"
    @ONLY
)

# Third-party dependencies
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

# MariaDB Connector/C static configuration
set(DEFAULT_CHARSET "latin1" CACHE STRING "" FORCE)
set(WITH_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(WITH_CURL OFF CACHE BOOL "" FORCE)
set(WITH_EXTERNAL_ZLIB OFF CACHE BOOL "" FORCE)
set(WITH_DYNCOL OFF CACHE BOOL "" FORCE)
set(WITH_TOOLS OFF CACHE BOOL "" FORCE)
set(WITH_ICONV OFF CACHE BOOL "" FORCE)
set(DEFAULT_SSL_VERIFY_SERVER_CERT OFF CACHE BOOL "" FORCE)
set(CLIENT_PLUGIN_CACHING_SHA2_PASSWORD "STATIC" CACHE STRING "" FORCE)
set(CLIENT_PLUGIN_SHA256_PASSWORD "STATIC" CACHE STRING "" FORCE)
set(CLIENT_PLUGIN_CLIENT_ED25519 "STATIC" CACHE STRING "" FORCE)
set(CLIENT_PLUGIN_PARSEC "STATIC" CACHE STRING "" FORCE)
set(CLIENT_PLUGIN_MYSQL_CLEAR_PASSWORD "OFF" CACHE STRING "" FORCE)
set(CLIENT_PLUGIN_DIALOG "OFF" CACHE STRING "" FORCE)
set(CLIENT_PLUGIN_AUTH_GSSAPI_CLIENT "OFF" CACHE STRING "" FORCE)
set(CLIENT_PLUGIN_REMOTE_IO "OFF" CACHE STRING "" FORCE)
set(CLIENT_PLUGIN_ZSTD "OFF" CACHE STRING "" FORCE)
set(CLIENT_PLUGIN_PVIO_SHMEM "STATIC" CACHE STRING "" FORCE)

add_subdirectory(third_party/mariadb-connector-c)

# The open.mp SDK recognizes "x86" and "amd64" only. A 32-bit Linux reports "i686" and would get the ARM settings.
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^i[3-6]86$")
    set(CMAKE_SYSTEM_PROCESSOR "x86")
endif()
add_subdirectory(third_party/omp-sdk)
add_subdirectory(third_party/fmt)

function(mysqlplus_isolate_third_party target_name)
    if(TARGET ${target_name})
        get_target_property(_target_type ${target_name} TYPE)
        if(NOT _target_type STREQUAL "INTERFACE_LIBRARY")
            if(MSVC)
                target_compile_options(${target_name} PRIVATE /W0)
            else()
                target_compile_options(${target_name} PRIVATE -w)
            endif()
        endif()
        if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.25")
            set_target_properties(${target_name} PROPERTIES SYSTEM ON)
        endif()
    endif()
endfunction()

foreach(_tp_target IN ITEMS
    mariadbclient mariadb_obj libmariadb zlib ed25519_ref10
    OMP-SDK glm robin_hood span-lite string-view-lite fmt
)
    mysqlplus_isolate_third_party(${_tp_target})
endforeach()

# Core static library of pure modules + AMX helpers (reusable by unit tests)
add_library(mysqlplus_core STATIC
    src/amx/AmxString.cpp
    src/amx/Callback.cpp
    src/amx/DebugTrace.cpp
    src/amx/ScriptRegistry.cpp
    src/core/Dispatcher.cpp
    src/core/IniFile.cpp
    src/core/Logger.cpp
    src/core/Numeric.cpp
    src/core/Options.cpp
    src/core/SqlFile.cpp
    src/core/SqlFormatter.cpp
    src/core/SqlTemplate.cpp
)

target_include_directories(mysqlplus_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_BINARY_DIR}/generated/include"
)

target_include_directories(mysqlplus_core
    SYSTEM PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/pawn-sdk"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/pawn-sdk/amx"
)

target_link_libraries(mysqlplus_core PUBLIC fmt::fmt)

if(WIN32)
    target_compile_definitions(mysqlplus_core PUBLIC _WIN32_WINNT=0x0601)
endif()

if(MSVC)
    target_compile_options(mysqlplus_core PRIVATE /W4 /EHsc)
    if(MYSQLPLUS_WARNINGS_AS_ERRORS)
        target_compile_options(mysqlplus_core PRIVATE /WX)
    endif()
else()
    target_compile_options(mysqlplus_core PRIVATE
        -Wall -Wextra -Wpedantic
        -mstackrealign -msse2 -mfpmath=sse
        -fvisibility=hidden -fvisibility-inlines-hidden
    )
    if(MYSQLPLUS_WARNINGS_AS_ERRORS)
        target_compile_options(mysqlplus_core PRIVATE -Werror)
    endif()
endif()

add_library(mysqlplus_db STATIC
    src/db/Connection.cpp
    src/db/Handle.cpp
    src/db/Result.cpp
    src/db/Transaction.cpp
    src/db/TransactionWatch.cpp
    src/db/Worker.cpp
    src/orm/Orm.cpp
)

target_include_directories(mysqlplus_db
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_BINARY_DIR}/generated/include"
)

target_include_directories(mysqlplus_db
    SYSTEM PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/mariadb-connector-c/include"
        "${CMAKE_BINARY_DIR}/third_party/mariadb-connector-c/include"
)

target_link_libraries(mysqlplus_db
    PUBLIC
        mysqlplus_core
        mariadbclient
)

if(WIN32)
    target_link_libraries(mysqlplus_db PUBLIC ws2_32)
else()
    target_link_libraries(mysqlplus_db PUBLIC pthread)
endif()

if(MSVC)
    target_compile_options(mysqlplus_db PRIVATE /W4 /EHsc)
    if(MYSQLPLUS_WARNINGS_AS_ERRORS)
        target_compile_options(mysqlplus_db PRIVATE /WX)
    endif()
else()
    target_compile_options(mysqlplus_db PRIVATE
        -Wall -Wextra -Wpedantic
        -mstackrealign -msse2 -mfpmath=sse
        -fvisibility=hidden -fvisibility-inlines-hidden
    )
    if(MYSQLPLUS_WARNINGS_AS_ERRORS)
        target_compile_options(mysqlplus_db PRIVATE -Werror)
    endif()
endif()

if(MYSQLPLUS_BUILD_PLUGIN)
    set(MYSQL_PLUGIN_SOURCES
        src/entry/Host.cpp
        src/entry/OmpComponent.cpp
        src/entry/SampPlugin.cpp
        src/natives/AsyncDispatch.cpp
        src/natives/CacheNatives.cpp
        src/natives/MysqlNatives.cpp
        src/natives/NativeTable.cpp
        src/natives/OrmNatives.cpp
        src/natives/PlusNatives.cpp
        third_party/pawn-sdk/amxplugin.cpp
    )

    if(WIN32)
        list(APPEND MYSQL_PLUGIN_SOURCES
            src/entry/mysql.def
            "${CMAKE_BINARY_DIR}/generated/mysql.rc"
        )
    endif()

    add_library(mysql SHARED ${MYSQL_PLUGIN_SOURCES})

    set_target_properties(mysql PROPERTIES
        PREFIX ""
        OUTPUT_NAME "mysql"
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
        LIBRARY_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
        LIBRARY_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
    )

    target_include_directories(mysql
        PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
            "${CMAKE_BINARY_DIR}/generated/include"
    )

    target_include_directories(mysql
        SYSTEM PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/pawn-sdk"
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/pawn-sdk/amx"
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/mariadb-connector-c/include"
            "${CMAKE_BINARY_DIR}/third_party/mariadb-connector-c/include"
    )

    set_source_files_properties(third_party/pawn-sdk/amxplugin.cpp PROPERTIES
        COMPILE_FLAGS "$<IF:$<CXX_COMPILER_ID:MSVC>,/W0,-w>"
    )

    if(MSVC)
        target_compile_options(mysqlplus_core PRIVATE $<$<CONFIG:Release>:/Zi>)
        target_compile_options(mysqlplus_db PRIVATE $<$<CONFIG:Release>:/Zi>)
        target_compile_options(mysql PRIVATE /W4 /EHsc $<$<CONFIG:Release>:/Zi>)
        target_link_options(mysql PRIVATE $<$<CONFIG:Release>:/DEBUG:FULL> $<$<CONFIG:Release>:/OPT:REF> $<$<CONFIG:Release>:/OPT:ICF>)
        if(MYSQLPLUS_WARNINGS_AS_ERRORS)
            target_compile_options(mysql PRIVATE /WX)
        endif()
    else()
        target_compile_options(mysql PRIVATE
            -Wall -Wextra -Wpedantic
            -mstackrealign -msse2 -mfpmath=sse
            -fvisibility=hidden -fvisibility-inlines-hidden
        )
        if(MYSQLPLUS_WARNINGS_AS_ERRORS)
            target_compile_options(mysql PRIVATE -Werror)
        endif()
        target_link_options(mysql PRIVATE
            -static-libgcc
            -static-libstdc++
            -Wl,--exclude-libs,ALL
            -Wl,-Bsymbolic
            "-Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/src/entry/exports.map"
            -Wl,-z,noexecstack
        )
        if(UNIX AND NOT APPLE)
            target_link_options(mysql PRIVATE -Wl,-z,defs)
        endif()
    endif()

    target_link_libraries(mysql PRIVATE
        mysqlplus_db
        mysqlplus_core
        mariadbclient
        OMP-SDK
    )

    if(WIN32)
        target_link_libraries(mysql PRIVATE ws2_32 secur32 crypt32 bcrypt shlwapi)
    else()
        target_link_libraries(mysql PRIVATE pthread dl rt)
    endif()
endif()
