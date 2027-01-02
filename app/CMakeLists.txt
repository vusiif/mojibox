get_property(toolbox_tool_targets GLOBAL PROPERTY TOOLBOX_TOOL_TARGETS)

add_library(ToolboxShell STATIC MainWindow.h MainWindow.cpp)
target_link_libraries(ToolboxShell PUBLIC ToolboxUI)
if(WIN32)
    target_link_libraries(ToolboxShell PRIVATE dwmapi)
endif()
target_include_directories(ToolboxShell PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

add_library(ToolboxAppLib STATIC Application.h Application.cpp)
target_include_directories(ToolboxAppLib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ToolboxAppLib PUBLIC ToolboxShell ${toolbox_tool_targets})
# The project() version is the single source; the app and the package both read it.
target_compile_definitions(ToolboxAppLib PRIVATE TOOLBOX_VERSION="${PROJECT_VERSION}")

add_executable(Toolbox WIN32 main.cpp)
set_target_properties(Toolbox PROPERTIES OUTPUT_NAME Mojibox)
target_link_libraries(Toolbox PRIVATE ToolboxAppLib)
if(WIN32)
    configure_file(Mojibox.rc.in Mojibox.rc @ONLY)
    target_sources(Toolbox PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/Mojibox.rc")
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/Mojibox.rc" PROPERTIES
        OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Mojibox.ico")
endif()
