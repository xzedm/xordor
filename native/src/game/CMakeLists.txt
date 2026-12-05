# The game player: runs a scene with its scripts and physics, no editor.
add_executable(game main.cpp)
target_link_libraries(game PRIVATE Xordor::Engine)
xe_set_warnings(game)
