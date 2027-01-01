cmake_minimum_required(VERSION 3.16)
project(QuickPalette VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# ==================== 1. MAIN LIGHTWEIGHT LAUNCHER (ZERO ONNX DEPENDENCY -> 0 MB IDLE OCR RAM!) ====================
set(QP_SOURCES
    src/main.cpp
    src/core/win_ocr.cpp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/app.rc" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/app.ico")
    list(APPEND QP_SOURCES resources/app.rc)
endif()

add_executable(QuickPalette WIN32 ${QP_SOURCES})

target_include_directories(QuickPalette PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources"
)

target_compile_definitions(QuickPalette PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
)

if(MSVC)
    target_compile_options(QuickPalette PRIVATE
        /utf-8
        /EHsc
        /MP
        /W3
        /GS
        $<$<CONFIG:Release>:/O2;/GL>
    )
    target_link_options(QuickPalette PRIVATE
        /SUBSYSTEM:WINDOWS
        /DYNAMICBASE
        /NXCOMPAT
        /HIGHENTROPYVA
        /CETCOMPAT
        $<$<CONFIG:Release>:/LTCG;/OPT:REF;/OPT:ICF>
    )
endif()

target_link_libraries(QuickPalette PRIVATE
    user32
    gdi32
    gdiplus
    d2d1
    dwrite
    shell32
    ole32
    oleaut32
    uuid
    comctl32
    comdlg32
    dwmapi
    shlwapi
    advapi32
    crypt32
    bcrypt
    winhttp
    powrprof
    uxtheme
    propsys
    runtimeobject
)

# ==================== 2. ON-DEMAND ONE-SHOT TEXIFY OCR HELPER (qp_texify_ocr.exe) ====================
set(ONNXRUNTIME_ROOT "" CACHE PATH "Path to unpacked onnxruntime-win-x64 SDK (contains include/ and lib/)")

if(ONNXRUNTIME_ROOT)
    set(TEXIFY_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src/tools/texify_ocr_main.cpp")
    set(ORT_INC "${ONNXRUNTIME_ROOT}/include")
    set(ORT_LIB "${ONNXRUNTIME_ROOT}/lib/onnxruntime.lib")
    set(ORT_DLL "${ONNXRUNTIME_ROOT}/lib/onnxruntime.dll")

    if(NOT EXISTS "${TEXIFY_SRC}")
        message(FATAL_ERROR "ONNXRUNTIME_ROOT is set, but missing ${TEXIFY_SRC}!")
    endif()
    if(NOT EXISTS "${ORT_INC}/onnxruntime_cxx_api.h")
        message(FATAL_ERROR "Missing ${ORT_INC}/onnxruntime_cxx_api.h in ONNXRUNTIME_ROOT.")
    endif()
    if(NOT EXISTS "${ORT_LIB}")
        message(FATAL_ERROR "Missing ${ORT_LIB} in ONNXRUNTIME_ROOT.")
    endif()
    if(NOT EXISTS "${ORT_DLL}")
        message(FATAL_ERROR "Missing ${ORT_DLL} in ONNXRUNTIME_ROOT.")
    endif()

    set(TEXIFY_SOURCES "${TEXIFY_SRC}")
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/ocr_helper.rc")
        list(APPEND TEXIFY_SOURCES resources/ocr_helper.rc)
    endif()

    message(STATUS "Building on-demand Texify OCR helper (qp_texify_ocr.exe) with ONNX Runtime: ${ONNXRUNTIME_ROOT}")
    add_executable(qp_texify_ocr ${TEXIFY_SOURCES})

    target_include_directories(qp_texify_ocr PRIVATE "${ORT_INC}")
    target_compile_definitions(qp_texify_ocr PRIVATE UNICODE _UNICODE NOMINMAX)

    if(MSVC)
        target_compile_options(qp_texify_ocr PRIVATE
            /utf-8
            /EHsc
            /MP
            /W3
            /GS
            $<$<CONFIG:Release>:/O2;/GL>
        )
        target_link_options(qp_texify_ocr PRIVATE
            /SUBSYSTEM:CONSOLE
            /DYNAMICBASE
            /NXCOMPAT
            /HIGHENTROPYVA
            /CETCOMPAT
            $<$<CONFIG:Release>:/LTCG;/OPT:REF;/OPT:ICF>
        )
    endif()

    target_link_libraries(qp_texify_ocr PRIVATE
        "${ORT_LIB}"
        gdiplus
        user32
    )

    add_custom_command(TARGET qp_texify_ocr POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${ORT_DLL}"
            "$<TARGET_FILE_DIR:qp_texify_ocr>/onnxruntime.dll"
        COMMENT "Copying onnxruntime.dll next to qp_texify_ocr.exe"
    )
endif()
