#pragma once

#include "gl_loader.hpp"

#include <array>
#include <deque>
#include <string_view>
#include <vector>

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct Color {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

struct Vertex2D {
    float x = 0.0f;
    float y = 0.0f;
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

struct Particle2D {
    Vec2 pos{};
    Vec2 vel{};
    Color color{};
    float radius = 4.0f;
    float age = 0.0f;
    float lifetime = 0.5f;
};

class ParticleSystem2D {
public:
    void clear();
    void spawnBurst(Vec2 origin, int count, Color primary, Color secondary,
                    float minSpeed = 55.0f, float maxSpeed = 195.0f,
                    float minRadius = 2.5f, float maxRadius = 6.5f,
                    float minLife = 0.35f, float maxLife = 0.70f);
    void update(float dt, float gravityY = 140.0f, float drag = 3.5f);
    void render(class BatchRenderer2D& r) const;

private:
    std::vector<Particle2D> particles_;
};

struct TrailNode2D {
    Vec2 pos{};
    float radius = 6.0f;
    float age = 0.0f;
    float lifetime = 0.24f;
};

class MotionTrail2D {
public:
    void clear();
    void record(Vec2 pos, float radius, float lifetime = 0.24f);
    void update(float dt);
    void render(class BatchRenderer2D& r, Color headColor, Color tailColor) const;

private:
    std::deque<TrailNode2D> nodes_;
};

class BatchRenderer2D {
public:
    bool init(const GLFunctions& gl, int width, int height);
    void shutdown();

    void setViewport(int width, int height);
    void beginFrame(Color clearColor);

    void addTri(Vec2 a, Vec2 b, Vec2 c, Color col);
    void addRect(float x, float y, float w, float h, Color col);
    void addCircle(Vec2 center, float radius, Color col, int segments = 24,
                   float scaleX = 1.0f, float scaleY = 1.0f, float rotRad = 0.0f);
    void addParticles(const ParticleSystem2D& particles);
    void addMotionTrail(const MotionTrail2D& trail, Color headColor, Color tailColor);

    void addText(std::string_view text, float x, float y, float pixelScale, Color col);
    float measureTextWidth(std::string_view text, float pixelScale, float charSpacingPx = 1.0f) const;

    void flush();

private:
    GLuint compileShader(GLenum type, const char* src);

    const GLFunctions* gl_ = nullptr;
    GLuint program_ = 0;
    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLint projLoc_ = -1;
    int width_ = 800;
    int height_ = 600;
    std::array<float, 16> ortho_{};
    std::vector<Vertex2D> vertices_;
};