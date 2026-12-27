cmake_minimum_required(VERSION 3.16)
project(QuickPalette LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(QP_SOURCES
    src/main.cpp
)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/resources/app.rc")
    list(APPEND QP_SOURCES resources/app.rc)
endif()

add_executable(QuickPalette WIN32 ${QP_SOURCES})

target_include_directories(QuickPalette PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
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
        $<$<CONFIG:Release>:/O2;/GL>
    )
    target_link_options(QuickPalette PRIVATE
        /SUBSYSTEM:WINDOWS
        $<$<CONFIG:Release>:/LTCG;/OPT:REF;/OPT:ICF>
    )
endif()

target_link_libraries(QuickPalette PRIVATE
    user32
    gdi32
    gdiplus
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
    winhttp
    powrprof
    uxtheme
    propsys
)
