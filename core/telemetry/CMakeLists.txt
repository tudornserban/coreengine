# core.telemetry — headless trace, digest, determinism fuzz, offline batch runner.
set(CORE_TELEMETRY_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/BatchMatchRunner.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/DeterminismVerifier.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/EventTraceBuffer.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/GenomePolicy.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/MatchDigest.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/ReferenceMatch.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/TelemetrySink.cpp
)

add_library(coreengine_telemetry OBJECT ${CORE_TELEMETRY_SOURCES})
target_include_directories(coreengine_telemetry PUBLIC ${PROJECT_SOURCE_DIR})
