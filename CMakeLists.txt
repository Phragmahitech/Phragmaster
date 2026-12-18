cmake_minimum_required(VERSION 3.22)

# --- Réglages à personnaliser -------------------------------------------------
set(PHRAGMASTER_PRODUCT_NAME "Phragmaster")          # nom du plugin dans le DAW, et nom du fichier .vst3
set(PHRAGMASTER_COMPANY_NAME "Phragma")          # nom affiché comme éditeur dans le DAW
set(PHRAGMASTER_BUNDLE_ID    "com.phragma.phragmaster")
# -----------------------------------------------------------------------------
# Ne changer ni PLUGIN_MANUFACTURER_CODE ni PLUGIN_CODE : ce sont eux (et pas le nom)
# qui permettent aux DAW de retrouver le plugin dans les projets.

# macOS : binaire universel (Apple Silicon + Intel), compatible macOS 10.13+
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "Version minimale de macOS")
if(NOT DEFINED CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Architectures macOS")
endif()

# Windows : runtime C++ lié en statique -> aucun "Visual C++ Redistributable" à installer
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(Phragmaster VERSION 1.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(PHRAGMASTER_COPY_AFTER_BUILD "Copier le plugin dans le dossier VST3 du système après la compilation" OFF)
option(PHRAGMASTER_BUILD_TESTS "Compiler les tests" OFF)

# --- JUCE (téléchargé automatiquement) ---------------------------------------
# Pour utiliser une copie locale : -DFETCHCONTENT_SOURCE_DIR_JUCE=/chemin/vers/JUCE
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.15
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(JUCE)

# --- Plugin ------------------------------------------------------------------
juce_add_plugin(Phragmaster
    PRODUCT_NAME                "${PHRAGMASTER_PRODUCT_NAME}"
    COMPANY_NAME                "${PHRAGMASTER_COMPANY_NAME}"
    BUNDLE_ID                   "${PHRAGMASTER_BUNDLE_ID}"
    PLUGIN_MANUFACTURER_CODE    Phrg
    PLUGIN_CODE                 Phms
    FORMATS                     VST3
    VST3_CATEGORIES             Fx
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     ${PHRAGMASTER_COPY_AFTER_BUILD})

target_sources(Phragmaster PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

# Police de l'interface (Chakra Petch, licence OFL : voir Assets/ChakraPetch-OFL.txt), embarquée dans le plugin
juce_add_binary_data(PhragmasterAssets SOURCES
    Assets/ChakraPetch-SemiBold.ttf
    Assets/ChakraPetch-Bold.ttf)
set_target_properties(PhragmasterAssets PROPERTIES POSITION_INDEPENDENT_CODE TRUE)

target_compile_definitions(Phragmaster PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    PHRAGMASTER_VERSION="${PROJECT_VERSION}")

target_link_libraries(Phragmaster
    PRIVATE
        juce::juce_audio_processors
        PhragmasterAssets
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)

# --- Tests (optionnels) ------------------------------------------------------
if(PHRAGMASTER_BUILD_TESTS)
    enable_testing()

    # Moteur seul, sans JUCE
    add_executable(PhragmasterEngineTests Tests/EngineTests.cpp)
    if(NOT MSVC)
        target_compile_options(PhragmasterEngineTests PRIVATE -O2)
    endif()
    target_include_directories(PhragmasterEngineTests PRIVATE Source)
    add_test(NAME engine COMMAND PhragmasterEngineTests)

    # Plugin complet (paramètres, synchro tempo, état, interface)
    juce_add_console_app(PhragmasterPluginTests PRODUCT_NAME "PhragmasterPluginTests")
    target_sources(PhragmasterPluginTests PRIVATE
        Tests/PluginTests.cpp
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp)
    target_compile_definitions(PhragmasterPluginTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1
        PHRAGMASTER_VERSION="${PROJECT_VERSION}")
    target_link_libraries(PhragmasterPluginTests PRIVATE
        juce::juce_audio_processors
        PhragmasterAssets
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
    add_test(NAME plugin COMMAND PhragmasterPluginTests)

    # Outil de calibrage (WAV -> WAV)
    add_executable(PhragmasterRender Tools/render.cpp)
    target_include_directories(PhragmasterRender PRIVATE Source)

endif()
