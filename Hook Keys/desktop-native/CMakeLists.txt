cmake_minimum_required(VERSION 3.22)

# Bronze Keys 2.0 para Windows e macOS legacy: app nativo (JUCE para janela, áudio e MIDI; Skia
# para desenhar) com o mesmo motor C++ do iPad/Mac, sem WebView. A interface copia o app nativo
# do Mac (Swift) tela por tela. O motor usa std::filesystem: o mínimo no Mac é o 10.15.
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "macOS mínimo")
# O macOS legacy roda em Mac Intel e Apple Silicon: app universal (o Skia já vem com as duas).
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Arquiteturas do Mac")

project(BronzeKeysDesktop VERSION 2.0.1 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    # Textos em português direto no código (UTF-8). O CRT é o /MD padrão, o mesmo do Skia.
    add_compile_options(/utf-8)
endif()

include(FetchContent)
FetchContent_Declare(juce
    URL https://codeload.github.com/juce-framework/JUCE/tar.gz/refs/tags/8.0.8)
FetchContent_MakeAvailable(juce)

set(HOOK_KEYS_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(HOOK_KEYS_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(${HOOK_KEYS_ROOT}/native-engine ${CMAKE_BINARY_DIR}/native-engine)

# Skia compilado por scripts/build-skia-desktop.sh (Mac) ou .ps1 (Windows).
set(BRONZE_SKIA_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party/skia)
if(APPLE)
    set(BRONZE_SKIA_LIBRARY ${BRONZE_SKIA_DIR}/lib/macos/libskia.a)
elseif(ANDROID)
    # scripts/build-skia-android.sh (o app Android nativo fica em android-native/).
    set(BRONZE_SKIA_LIBRARY ${BRONZE_SKIA_DIR}/lib/android/${ANDROID_ABI}/libskia.a)
else()
    set(BRONZE_SKIA_LIBRARY ${BRONZE_SKIA_DIR}/lib/windows/skia.lib)
endif()
if(NOT EXISTS ${BRONZE_SKIA_LIBRARY})
    message(FATAL_ERROR "Skia não encontrado em ${BRONZE_SKIA_LIBRARY}. Rode scripts/build-skia-desktop primeiro.")
endif()

juce_add_gui_app(BronzeKeysDesktop
    PRODUCT_NAME "Bronze Keys"
    COMPANY_NAME "Hook Developer"
    BUNDLE_ID com.hookdeveloper.hookkeys
    VERSION ${PROJECT_VERSION}
    ICON_BIG ${HOOK_KEYS_ROOT}/src-tauri/icons/icon.png
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "O Bronze Keys usa a sua voz no Vocoder e, no CAM, para gravar junto com o vídeo."
    CAMERA_PERMISSION_ENABLED TRUE
    CAMERA_PERMISSION_TEXT "O CAM do Bronze Keys usa a câmera para mostrar e gravar você tocando, com o teclado e o display de acordes por cima."
    # Sem isto um macOS mais antigo tenta abrir o app e ele cai no dyld, em vez do aviso do sistema.
    PLIST_TO_MERGE "<plist><dict><key>LSMinimumSystemVersion</key><string>10.15</string></dict></plist>")

target_sources(BronzeKeysDesktop PRIVATE
    Source/Main.cpp
    Source/engine/EngineHost.cpp
    Source/engine/VoiceInput.cpp
    Source/model/AppModel.cpp
    Source/model/AppModelLibrary.cpp
    Source/model/AppModelSynth.cpp
    Source/model/Catalog.cpp
    Source/model/ChordName.cpp
    Source/model/ModuleEngine.cpp
    Source/model/Portable.cpp
    Source/model/Zip.cpp
    Source/model/AppModelBackup.cpp
    Source/model/AppModelMigration.cpp
    Source/model/AppModelRecording.cpp
    Source/model/Drummer.cpp
    Source/model/AppModelDrummer.cpp
    Source/model/AppModelVocoder.cpp
    Source/ui/DrummerScreen.cpp
    Source/model/CameraController.cpp
    Source/ui/CameraScreen.cpp
    Source/ui/Gfx.cpp
    Source/platform/PickedFiles.cpp
    Source/ui/LibraryScreen.cpp
    Source/ui/Overlay.cpp
    Source/ui/PlayerView.cpp
    Source/ui/SettingsScreen.cpp
    Source/ui/SkiaView.cpp
    Source/ui/UnlockScreen.cpp
    Source/ui/ModuleEditor.cpp
    Source/ui/ModuleEditorAdvanced.cpp
    Source/ui/VocoderPage.cpp
    Source/ui/Prompt.cpp
    Source/ui/TextField.cpp
    Source/ui/SynthScreen.cpp
    Source/ui/OrganScreen.cpp
    Source/ui/PadsScreen.cpp
    Source/ui/PlayerDialogs.cpp
    Source/model/AppModelPads.cpp
    Source/model/AppModelMidi.cpp
    Source/model/AppModelPlaylist.cpp
    Source/ui/PlaylistScreen.cpp
    Source/model/AudioDecode.cpp
    Source/ui/ParameterCard.cpp
    Source/ui/Widgets.cpp)
if(APPLE)
    target_sources(BronzeKeysDesktop PRIVATE Source/platform/WindowStyle_mac.mm Source/platform/Camera_mac.mm)
    # CAM: AVFoundation com ARC (as referências dos objetos do sistema ficam por conta do compilador).
    set_source_files_properties(Source/platform/Camera_mac.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
elseif(ANDROID)
    target_sources(BronzeKeysDesktop PRIVATE Source/platform/WindowStyle_android.cpp Source/platform/Camera_android.cpp
        Source/platform/SkiaGL_android.cpp)
    # O Java.java do JUCE abre a biblioteca com este nome.
    set_target_properties(BronzeKeysDesktop PROPERTIES OUTPUT_NAME juce_jni)
else()
    target_sources(BronzeKeysDesktop PRIVATE Source/platform/WindowStyle_win.cpp Source/platform/Camera_win.cpp Source/platform/WaveOut_win.cpp)
endif()

target_include_directories(BronzeKeysDesktop PRIVATE Source ${BRONZE_SKIA_DIR})

target_compile_definitions(BronzeKeysDesktop PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    # Efeitos e músicas em MP3: no Windows pelo decodificador do sistema (Windows Media); no Mac pelo Core Audio.
    $<$<PLATFORM_ID:Windows>:JUCE_USE_WINDOWS_MEDIA_FORMAT=1>
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:BronzeKeysDesktop,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:BronzeKeysDesktop,JUCE_VERSION>")

# ASIO (Windows): só os cabeçalhos da Steinberg que o JUCE 8.0.15 distribui; o JUCE 8.0.8 usado aqui ainda
# os pede de fora. Eles são baixados na configuração e não entram no repositório. A licença deles é a da
# Steinberg (contrato assinado) ou a GPLv3: ver LICENSE.txt na mesma pasta.
if(WIN32)
    option(BRONZE_ASIO "Driver ASIO na lista de drivers de áudio" ON)
    if(BRONZE_ASIO)
        set(BRONZE_ASIO_DIR ${CMAKE_BINARY_DIR}/asio)
        set(BRONZE_ASIO_URL https://raw.githubusercontent.com/juce-framework/JUCE/8.0.15/modules/juce_audio_devices/native/asio)
        foreach(entry
                "asio.h=93d2f80d49b4ac9c963514e7c1307ab5111d8104246192233745beb058534ea1"
                "asiosys.h=f44a1ed0fd7c056ff047aeebc4c05a8c185f0585a24d8debc55c70107777dbef"
                "iasiodrv.h=86ad4788452c74823653cf57d4bd557c48bb6542d7e6eb7fff80102c705a066d")
            string(REPLACE "=" ";" entry ${entry})
            list(GET entry 0 header)
            list(GET entry 1 hash)
            file(DOWNLOAD ${BRONZE_ASIO_URL}/${header} ${BRONZE_ASIO_DIR}/${header} EXPECTED_HASH SHA256=${hash} TLS_VERIFY ON)
        endforeach()
        target_include_directories(BronzeKeysDesktop PRIVATE ${BRONZE_ASIO_DIR})
        target_compile_definitions(BronzeKeysDesktop PRIVATE JUCE_ASIO=1)
    endif()
endif()

# MP3 · 320 kbps das gravações (My Record › Exportar): o mesmo LAME 3.100 do app do Mac.
set(BRONZE_LAME_DIR ${HOOK_KEYS_ROOT}/native-engine/third_party/lame)
add_library(bronze_lame STATIC
    ${BRONZE_LAME_DIR}/VbrTag.c ${BRONZE_LAME_DIR}/bitstream.c ${BRONZE_LAME_DIR}/encoder.c ${BRONZE_LAME_DIR}/fft.c
    ${BRONZE_LAME_DIR}/gain_analysis.c ${BRONZE_LAME_DIR}/id3tag.c ${BRONZE_LAME_DIR}/lame.c ${BRONZE_LAME_DIR}/newmdct.c
    ${BRONZE_LAME_DIR}/presets.c ${BRONZE_LAME_DIR}/psymodel.c ${BRONZE_LAME_DIR}/quantize.c ${BRONZE_LAME_DIR}/quantize_pvt.c
    ${BRONZE_LAME_DIR}/reservoir.c ${BRONZE_LAME_DIR}/set_get.c ${BRONZE_LAME_DIR}/tables.c ${BRONZE_LAME_DIR}/takehiro.c
    ${BRONZE_LAME_DIR}/util.c ${BRONZE_LAME_DIR}/vbrquantize.c ${BRONZE_LAME_DIR}/version.c)
target_include_directories(bronze_lame PUBLIC ${BRONZE_LAME_DIR})
if(MSVC)
    # O config.h do LAME é o do configure (unix); no Windows os cabeçalhos certos vêm do machine.h.
    target_compile_definitions(bronze_lame PRIVATE HAVE_CONFIG_H _CRT_SECURE_NO_WARNINGS)
    target_compile_options(bronze_lame PRIVATE /w)
else()
    target_compile_definitions(bronze_lame PRIVATE HAVE_CONFIG_H)
    target_compile_options(bronze_lame PRIVATE -w)
endif()

target_link_libraries(BronzeKeysDesktop PRIVATE
    hook_keys_engine
    bronze_lame
    ${BRONZE_SKIA_LIBRARY}
    juce::juce_gui_extra
    juce::juce_audio_utils
    juce::juce_audio_devices
    juce::juce_data_structures
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

if(APPLE)
    target_link_libraries(BronzeKeysDesktop PRIVATE "-framework CoreText" "-framework CoreGraphics" "-framework CoreFoundation" "-framework Cocoa"
        "-framework AVFoundation" "-framework CoreMedia" "-framework CoreVideo")
elseif(WIN32)
    # CAM: Media Foundation (câmera, H.264 e AAC).
    target_link_libraries(BronzeKeysDesktop PRIVATE dwmapi mfplat mfreadwrite mf mfuuid ole32 propsys winmm)
elseif(ANDROID)
    target_link_libraries(BronzeKeysDesktop PRIVATE juce::juce_opengl EGL GLESv3 android log mediandk camera2ndk)
endif()
# No Android os recursos entram no pacote pelo Gradle (android-native/app/build.gradle).
if(ANDROID)
    return()
endif()

# Ícone do Mac: o mesmo desenho do app da loja (fundo preto) já no formato da barra do macOS, porque
# os Macs antigos não recortam o ícone sozinhos. Entra no lugar do que o JUCE gera do ICON_BIG (Windows).
if(APPLE)
    add_custom_command(TARGET BronzeKeysDesktop POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/Resources/Icon.icns
            "$<TARGET_BUNDLE_CONTENT_DIR:BronzeKeysDesktop>/Resources/Icon.icns")
endif()

# Sons de fábrica que o motor lê do disco, a fonte e a logo do app.
if(APPLE)
    set(BRONZE_RESOURCES_DIR "$<TARGET_BUNDLE_CONTENT_DIR:BronzeKeysDesktop>/Resources")
else()
    set(BRONZE_RESOURCES_DIR "$<TARGET_FILE_DIR:BronzeKeysDesktop>/resources")
endif()
foreach(folder hook-b3 pads felt)
    add_custom_command(TARGET BronzeKeysDesktop POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${HOOK_KEYS_ROOT}/native-engine/assets/${folder} ${BRONZE_RESOURCES_DIR}/${folder})
endforeach()
add_custom_command(TARGET BronzeKeysDesktop POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${HOOK_KEYS_ROOT}/ios/App/App/BronzeDrummer ${BRONZE_RESOURCES_DIR}/BronzeDrummer
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${HOOK_KEYS_ROOT}/ios/App/App/BronzeLoops ${BRONZE_RESOURCES_DIR}/BronzeLoops
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${HOOK_KEYS_ROOT}/public/assets/fx/fx-1 ${BRONZE_RESOURCES_DIR}/fx-1
    COMMAND ${CMAKE_COMMAND} -E copy
        ${HOOK_KEYS_ROOT}/assets/ModuleFactory.json ${BRONZE_RESOURCES_DIR}/ModuleFactory.json
    COMMAND ${CMAKE_COMMAND} -E copy
        ${HOOK_KEYS_ROOT}/assets/InstrumentCatalog.json ${BRONZE_RESOURCES_DIR}/InstrumentCatalog.json
    COMMAND ${CMAKE_COMMAND} -E copy
        ${HOOK_KEYS_ROOT}/assets/CatSynth.json ${BRONZE_RESOURCES_DIR}/CatSynth.json
    COMMAND ${CMAKE_COMMAND} -E copy
        ${HOOK_KEYS_ROOT}/ios/App/App/Fonts/JetBrainsMono-ExtraBold.ttf ${BRONZE_RESOURCES_DIR}/JetBrainsMono-ExtraBold.ttf
    COMMAND ${CMAKE_COMMAND} -E copy
        ${HOOK_KEYS_ROOT}/ios/App/App/Assets.xcassets/BronzeBrand.imageset/brand.png ${BRONZE_RESOURCES_DIR}/brand.png
    COMMAND ${CMAKE_COMMAND} -E copy
        ${HOOK_KEYS_ROOT}/ios/App/App/Assets.xcassets/BronzeLibraryBackgroundMac.imageset/library-mac.jpg ${BRONZE_RESOURCES_DIR}/library-background.jpg
    COMMAND ${CMAKE_COMMAND} -E copy
        ${HOOK_KEYS_ROOT}/ios/App/App/Assets.xcassets/BronzeB3Organ.imageset/organ.jpg ${BRONZE_RESOURCES_DIR}/organ.jpg)
