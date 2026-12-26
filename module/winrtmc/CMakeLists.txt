# The dynamic JS module and the bytecode plugin share the same WinRT backend.
add_library(winrtmc_worker OBJECT media_worker.cpp)
target_compile_definitions(winrtmc_worker PRIVATE WINRT_LEAN_AND_MEAN)
target_link_libraries(winrtmc_worker PUBLIC runtimeobject)

add_library(winrtmc SHARED quickjs_winrtmc.cpp)
set_target_properties(winrtmc PROPERTIES PREFIX "")
target_link_libraries(winrtmc PRIVATE qjs winrtmc_worker)
