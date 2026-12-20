cmake_minimum_required(VERSION 3.20)
project(FloatPic VERSION 1.0.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")

# rc.exe resolves files referenced by app.rc relative to its working directory
# (the build directory), so stage the resources there first.
configure_file(res/app.manifest ${CMAKE_CURRENT_BINARY_DIR}/app.manifest COPYONLY)
configure_file(res/app.ico ${CMAKE_CURRENT_BINARY_DIR}/app.ico COPYONLY)

add_executable(FloatPic WIN32
    src/main.cpp
    res/app.rc
)

target_include_directories(FloatPic PRIVATE src res)
target_compile_definitions(FloatPic PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(FloatPic PRIVATE /W4 /utf-8 /permissive- /Zc:__cplusplus /guard:cf)
target_link_options(FloatPic PRIVATE /OPT:REF /OPT:ICF /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA)
target_link_libraries(FloatPic PRIVATE
    user32 gdi32 gdiplus ole32 uuid shell32 comdlg32 shlwapi
)
