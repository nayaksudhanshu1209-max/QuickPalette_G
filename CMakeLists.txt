cmake_minimum_required(VERSION 3.18)
project(QuickPalette LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(QuickPalette WIN32
    src/main.cpp
    resources/app.rc
)

target_compile_definitions(QuickPalette PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
)

target_include_directories(QuickPalette PRIVATE src)

if(MSVC)
    target_compile_options(QuickPalette PRIVATE
        /W3 /utf-8 /Gy /Gw
        $<$<CONFIG:Release>:/O2 /GL>
    )
    target_link_options(QuickPalette PRIVATE
        $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF>
    )
endif()

target_link_libraries(QuickPalette PRIVATE
    user32 gdi32 gdiplus dwmapi shell32 ole32 oleaut32
    advapi32 shlwapi comctl32 propsys uuid winhttp crypt32
)
