cmake_minimum_required(VERSION 3.22)

project(Perec VERSION 0.2.1 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Perec is Rack-first and has no plug-in yet: this builds the JUCE-free
# engine, its offline tools and its tests.
option(PEREC_BUILD_TOOLS "Build the offline renderers and the level tool" ON)
option(PEREC_ENABLE_SANITIZERS "Instrument development builds with ASan and UBSan" OFF)
option(PEREC_BUILD_FUZZER "Build PerecDspFuzz as a Clang libFuzzer target" OFF)
option(PEREC_REQUIRE_PYTHON_TESTS "Fail configuration when the Python checks cannot run" OFF)

include(CTest)

if(PEREC_ENABLE_SANITIZERS)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        message(FATAL_ERROR "PEREC_ENABLE_SANITIZERS requires Clang or GCC")
    endif()
    add_compile_options(-fsanitize=address,undefined,float-cast-overflow
                        -fno-sanitize-recover=all -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined,float-cast-overflow)
endif()

if(NOT MSVC)
    # The Rack toolchain never joins a multiply and an add into one rounding,
    # and neither does this build, so a render is the same bits wherever it
    # is built.
    add_compile_options(-ffp-contract=off)
endif()

add_subdirectory(External/ProtocodusDSP)

set(PEREC_DSP_SOURCES Source/DSP/PerecEngine.cpp Source/DSP/PerecInstruments.cpp)
set(PEREC_DSP_HEADERS
    Source/DSP/PerecControls.h
    Source/DSP/PerecEngine.h
    Source/DSP/PerecInstruments.h
    Source/DSP/PerecLevels.h
    Source/DSP/PerecMath.h
    Source/DSP/PerecModal.h
    Source/DSP/PerecModels.h
    Source/DSP/PerecParts.h
    Source/DSP/PerecPresets.h)

if(MSVC)
    set(PEREC_WARNINGS /W4 /permissive-)
else()
    set(PEREC_WARNINGS -Wall -Wextra -Wpedantic -Wshadow)
endif()

add_library(PerecDSP STATIC ${PEREC_DSP_SOURCES} ${PEREC_DSP_HEADERS})
target_include_directories(PerecDSP PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/Source")
target_link_libraries(PerecDSP PUBLIC Protocodus::DSP)
target_compile_features(PerecDSP PUBLIC cxx_std_20)
set_target_properties(PerecDSP PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(PerecDSP PRIVATE ${PEREC_WARNINGS})

# The Rack Extension toolchain is C++17 with -fno-builtin, no exceptions and
# no RTTI, and its heap aligns to 8 bytes. Compiling the shipping engine that
# way here keeps Source/DSP portable for the Rack adapter.
if(NOT MSVC)
    add_library(PerecDSPCxx17 OBJECT ${PEREC_DSP_SOURCES})
    target_include_directories(PerecDSPCxx17 PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
    target_link_libraries(PerecDSPCxx17 PRIVATE Protocodus::DSP)
    set_target_properties(PerecDSPCxx17 PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON
        CXX_EXTENSIONS OFF)
    target_compile_options(PerecDSPCxx17 PRIVATE ${PEREC_WARNINGS} -Werror -fno-builtin -fno-exceptions -fno-rtti)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        target_compile_options(PerecDSPCxx17 PRIVATE -fnew-alignment=8 -fno-aligned-allocation -Wover-aligned)
    endif()
endif()

find_package(Threads REQUIRED)

if(PEREC_BUILD_TOOLS)
    # The README demos from Docs/audio/midi (Tools/PresetDemoRenderer.h is
    # the shared portfolio copy; do not edit it here).
    add_executable(RenderPerecPresetDemos Tools/RenderPresetDemos.cpp)
    target_include_directories(RenderPerecPresetDemos PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Tools")
    target_link_libraries(RenderPerecPresetDemos PRIVATE PerecDSP Protocodus::DSP Threads::Threads)
    target_compile_options(RenderPerecPresetDemos PRIVATE ${PEREC_WARNINGS})

    # Each model's strokes, previews and knob tours, for listening and
    # measuring against recordings.
    add_executable(RenderPerec Tools/RenderPerec.cpp)
    target_link_libraries(RenderPerec PRIVATE PerecDSP Protocodus::DSP)
    target_compile_options(RenderPerec PRIVATE ${PEREC_WARNINGS})

    # The models' calibration gains (Source/DSP/PerecLevels.h).
    add_executable(PerecLevels Tools/PerecLevels.cpp)
    target_link_libraries(PerecLevels PRIVATE PerecDSP Protocodus::DSP)
    target_compile_options(PerecLevels PRIVATE ${PEREC_WARNINGS})
endif()

if(BUILD_TESTING)
    if(PEREC_REQUIRE_PYTHON_TESTS)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
    else()
        find_package(Python3 COMPONENTS Interpreter)
        if(NOT Python3_Interpreter_FOUND)
            message(WARNING "Python 3 not found: the demo-source check is not registered")
        endif()
    endif()

    # The models, the slots and the key map, and what every knob reaches.
    add_executable(PerecEngineTests Tests/EngineTests.cpp)
    target_link_libraries(PerecEngineTests PRIVATE PerecDSP Protocodus::DSP)
    target_compile_options(PerecEngineTests PRIVATE ${PEREC_WARNINGS})
    add_test(NAME Perec.Engine COMMAND PerecEngineTests)
    set_tests_properties(Perec.Engine PROPERTIES TIMEOUT 900)

    # U11: every control reaches held and new strokes after long play, and
    # U4: the parameter-extremes matrix, one rotation shard of it here
    # (Tests/ParameterMatrix.h is the shared portfolio copy; do not edit it here).
    add_executable(PerecParameterMatrixTests Tests/ParameterMatrixTests.cpp)
    target_link_libraries(PerecParameterMatrixTests PRIVATE PerecDSP Protocodus::DSP Threads::Threads)
    target_compile_options(PerecParameterMatrixTests PRIVATE ${PEREC_WARNINGS})
    add_test(NAME Perec.ParameterReach COMMAND PerecParameterMatrixTests --reach --jobs 4)
    set_tests_properties(Perec.ParameterReach PROPERTIES LABELS unit TIMEOUT 1800)
    add_test(NAME Perec.ParameterMatrix COMMAND PerecParameterMatrixTests --rotation --jobs 4)
    set_tests_properties(Perec.ParameterMatrix PROPERTIES LABELS fuzz TIMEOUT 3600)

    # The Rack's SDK refuses a global whose value is worked out when the
    # module loads. GCC folds library calls on constants and hides them, so
    # Clang is asked, with the SDK's -Wall -Wextra -Werror.
    if(CMAKE_GENERATOR_INSTANCE)
        set(PEREC_CLANG_HINTS
            "${CMAKE_GENERATOR_INSTANCE}/VC/Tools/Llvm/x64/bin"
            "${CMAKE_GENERATOR_INSTANCE}/VC/Tools/Llvm/bin")
    endif()
    find_program(PEREC_CLANGXX NAMES clang++ HINTS ${PEREC_CLANG_HINTS})
    if(PEREC_CLANGXX)
        list(TRANSFORM PEREC_DSP_SOURCES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/" OUTPUT_VARIABLE PEREC_DSP_PATHS)
        add_test(NAME Perec.NoLoadTimeGlobals
            COMMAND ${PEREC_CLANGXX} -std=c++17 -fsyntax-only -fno-builtin
                    -Wall -Wextra -Werror -Wglobal-constructors
                    -I${CMAKE_CURRENT_SOURCE_DIR}/Source
                    -I${CMAKE_CURRENT_SOURCE_DIR}/External/ProtocodusDSP/Source
                    ${PEREC_DSP_PATHS})
    endif()

    # U4 input fuzzing. PerecDspFuzzReplay is the harness with
    # FuzzHarness.h's main, replaying Tests/Fixtures/fuzz/ and then seeded
    # inputs; with PEREC_BUILD_FUZZER (Clang) PerecDspFuzz is a libFuzzer
    # target over coverage-instrumented DSP.
    file(GLOB PEREC_FUZZ_REGRESSIONS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Tests/Fixtures/fuzz/*")
    add_executable(PerecDspFuzzReplay Tests/DspFuzz.cpp)
    target_link_libraries(PerecDspFuzzReplay PRIVATE PerecDSP Protocodus::DSP)
    target_compile_definitions(PerecDspFuzzReplay PRIVATE PROTOCODUS_FUZZ_MAIN)
    add_test(NAME Perec.DspFuzzReplay COMMAND PerecDspFuzzReplay -seed=1 -runs=300 ${PEREC_FUZZ_REGRESSIONS})
    set_tests_properties(Perec.DspFuzzReplay PROPERTIES TIMEOUT 600)
    if(PEREC_BUILD_FUZZER)
        if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            message(FATAL_ERROR "PEREC_BUILD_FUZZER requires Clang")
        endif()
        add_executable(PerecDspFuzz Tests/DspFuzz.cpp ${PEREC_DSP_SOURCES})
        target_include_directories(PerecDspFuzz PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/Source")
        target_link_libraries(PerecDspFuzz PRIVATE Protocodus::DSP)
        target_compile_options(PerecDspFuzz PRIVATE
            -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
        target_link_options(PerecDspFuzz PRIVATE -fsanitize=fuzzer,address,undefined)
        # libFuzzer fuzzes only when given a corpus directory; it grows in the
        # build tree, and a crash's input is written to the build directory.
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/fuzz-corpus")
        add_test(NAME Perec.DspFuzz
                 COMMAND PerecDspFuzz -seed=1 -max_total_time=60 "-artifact_prefix=${CMAKE_CURRENT_BINARY_DIR}/"
                         "${CMAKE_CURRENT_BINARY_DIR}/fuzz-corpus")
        set_tests_properties(Perec.DspFuzz PROPERTIES TIMEOUT 600 LABELS fuzz)
    endif()

    if(Python3_Interpreter_FOUND)
        # The committed demo phrases are what the writer writes (G3a).
        add_test(NAME Perec.DemoMidiSources
                 COMMAND "${Python3_EXECUTABLE}" -B "${CMAKE_CURRENT_SOURCE_DIR}/Tools/write_preset_midi.py" --check)
    endif()

    if(PEREC_BUILD_TOOLS)
        # Every demo renders finite, audible, under the ceiling, 8-12 s long
        # and bit-identical on a second render.
        add_test(NAME Perec.AudioDemos
                 COMMAND RenderPerecPresetDemos --jobs 4 --check "${CMAKE_CURRENT_SOURCE_DIR}/Docs/audio/midi")
        set_tests_properties(Perec.AudioDemos PROPERTIES TIMEOUT 600 LABELS audio)

        # Every model's default stroke peaks at the calibrated level within
        # 0.05 dB: the gains in PerecLevels.h are current.
        add_test(NAME Perec.Levels COMMAND PerecLevels --check)
        set_tests_properties(Perec.Levels PROPERTIES TIMEOUT 600 LABELS audio)

        # U7: the demos' realtime factor on one thread against the budget in
        # Tools/RenderPresetDemos.cpp. Timing means nothing in an unoptimised
        # or instrumented build, so only Release without sanitizers has it.
        if(CMAKE_BUILD_TYPE STREQUAL "Release" AND NOT PEREC_ENABLE_SANITIZERS)
            add_test(NAME Perec.CpuBudget
                     COMMAND RenderPerecPresetDemos --cpu --json "${CMAKE_CURRENT_BINARY_DIR}/cpu.json"
                             "${CMAKE_CURRENT_SOURCE_DIR}/Docs/audio/midi")
            set_tests_properties(Perec.CpuBudget PROPERTIES TIMEOUT 900 LABELS perf RUN_SERIAL TRUE)
        endif()
    endif()

    # Every test carries exactly one tier label so CI selects tiers with
    # `ctest -L`; tests not labelled above are unit contracts.
    get_property(PEREC_TESTS DIRECTORY PROPERTY TESTS)
    foreach(test IN LISTS PEREC_TESTS)
        get_test_property(${test} LABELS test_labels)
        if(NOT test_labels)
            set_tests_properties(${test} PROPERTIES LABELS unit)
        endif()
    endforeach()
endif()
