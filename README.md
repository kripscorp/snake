# snake
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
SDL_VIDEODRIVER=wayland ./build/snake_wayland_gl 
