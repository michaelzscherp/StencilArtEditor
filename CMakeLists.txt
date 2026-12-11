cmake_minimum_required(VERSION 3.16)
project(ArtGui VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

# Qt 6 is the default. Qt 5 compatibility must be selected explicitly.
set(ARTGUI_QT_MAJOR_VERSION "6" CACHE STRING "Qt major version to build against")
set_property(CACHE ARTGUI_QT_MAJOR_VERSION PROPERTY STRINGS 6 5)
if(NOT ARTGUI_QT_MAJOR_VERSION MATCHES "^[56]$")
    message(FATAL_ERROR "ARTGUI_QT_MAJOR_VERSION must be 6 or 5")
endif()

set(QT_VERSION_MAJOR "${ARTGUI_QT_MAJOR_VERSION}")
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets Svg)

# Keep runtime plugins aligned with the kit, including when switching majors
# in an existing build directory. LOCATION is supported for imported targets.
if(TARGET Qt${QT_VERSION_MAJOR}::qmake)
    get_target_property(ARTGUI_QMAKE_EXECUTABLE Qt${QT_VERSION_MAJOR}::qmake LOCATION)
    execute_process(COMMAND "${ARTGUI_QMAKE_EXECUTABLE}" -query QT_INSTALL_PREFIX
        OUTPUT_VARIABLE ARTGUI_QT_PREFIX OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE ARTGUI_QT_PREFIX_RESULT)
    execute_process(COMMAND "${ARTGUI_QMAKE_EXECUTABLE}" -query QT_INSTALL_PLUGINS
        OUTPUT_VARIABLE ARTGUI_QT_PLUGINS OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE ARTGUI_QT_PLUGINS_RESULT)
    execute_process(COMMAND "${ARTGUI_QMAKE_EXECUTABLE}" -query QT_VERSION
        OUTPUT_VARIABLE ARTGUI_QT_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE ARTGUI_QT_VERSION_RESULT)
    if(NOT ARTGUI_QT_PREFIX_RESULT EQUAL 0 OR NOT ARTGUI_QT_PLUGINS_RESULT EQUAL 0 OR
       NOT ARTGUI_QT_VERSION_RESULT EQUAL 0)
        message(FATAL_ERROR "Cannot query the selected Qt kit's runtime paths")
    endif()
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/qt.conf"
        "[Paths]\nPrefix=${ARTGUI_QT_PREFIX}\nPlugins=${ARTGUI_QT_PLUGINS}\n")
endif()
message(STATUS "ArtGui uses Qt ${ARTGUI_QT_VERSION} from ${ARTGUI_QT_PREFIX}")

add_library(artgui_core
    src/document.cpp src/document.h
    src/layer.h src/pattern.h src/mask.h
    src/history.cpp src/history.h
    src/gradientutils.cpp src/gradientutils.h
    src/renderer.cpp src/renderer.h
    src/postprocess.cpp src/postprocess.h
    src/projectio.cpp src/projectio.h
)
target_include_directories(artgui_core PUBLIC src)
target_link_libraries(artgui_core PUBLIC Qt${QT_VERSION_MAJOR}::Widgets)

add_library(artgui_ui
    src/toolicons.cpp src/toolicons.h
    src/mainwindow.cpp src/mainwindow.h
    src/canvasview.cpp src/canvasview.h
    src/gradienteditor.cpp src/gradienteditor.h
    src/passepartouteditor.cpp src/passepartouteditor.h
    src/postprocesseditor.cpp src/postprocesseditor.h
    src/historypanel.cpp src/historypanel.h
)
target_link_libraries(artgui_ui PUBLIC artgui_core Qt${QT_VERSION_MAJOR}::Svg)
add_executable(artgui src/main.cpp)
target_link_libraries(artgui PRIVATE artgui_ui)
if(MSVC)
    target_compile_options(artgui_core PRIVATE /W4)
    target_compile_options(artgui_ui PRIVATE /W4)
else()
    target_compile_options(artgui_core PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(artgui_ui PRIVATE -Wall -Wextra -Wpedantic)
endif()

install(TARGETS artgui RUNTIME DESTINATION bin BUNDLE DESTINATION .)
