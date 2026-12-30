# snake
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
SDL_VIDEODRIVER=wayland ./build/snake_wayland_gl

Audio is on by default (SDL2, generated beeps — no assets needed).
To disable: `SNAKE_AUDIO=0 ./build/snake_wayland_gl` 
