#include "renderer.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <random>

namespace {

constexpr const char* kVertexShaderSrc = R"GLSL(
#version 330 core
layout (location = 0) in vec2 aPos;
layout (location = 1) in vec4 aColor;

uniform mat4 uProjection;

out vec4 vColor;

void main() {
    gl_Position = uProjection * vec4(aPos, 0.0, 1.0);
    vColor = aColor;
}
)GLSL";

constexpr const char* kFragmentShaderSrc = R"GLSL(
#version 330 core
in vec4 vColor;
out vec4 FragColor;

void main() {
    FragColor = vColor;
}
)GLSL";

constexpr float kTwoPi = 6.2831853071795864769f;

std::mt19937& particleRng() {
    static std::mt19937 rng{std::random_device{}()};
    return rng;
}

// 5x7 bitmap font rows (each row is a 5-bit mask: bit 4 = leftmost pixel, bit 0 = rightmost)
using Glyph5x7 = std::array<uint8_t, 7>;

constexpr Glyph5x7 glyphForChar(char rawCh) {
    char ch = static_cast<char>(std::toupper(static_cast<unsigned char>(rawCh)));
    switch (ch) {
        case '0': return {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E};
        case '1': return {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E};
        case '2': return {0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F};
        case '3': return {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E};
        case '4': return {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02};
        case '5': return {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E};
        case '6': return {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E};
        case '7': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08};
        case '8': return {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E};
        case '9': return {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C};
        case 'A': return {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
        case 'B': return {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
        case 'C': return {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
        case 'D': return {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E};
        case 'E': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
        case 'F': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10};
        case 'G': return {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F};
        case 'H': return {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
        case 'I': return {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E};
        case 'J': return {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C};
        case 'K': return {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11};
        case 'L': return {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
        case 'M': return {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
        case 'N': return {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11};
        case 'O': return {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
        case 'P': return {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10};
        case 'Q': return {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D};
        case 'R': return {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
        case 'S': return {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
        case 'T': return {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
        case 'U': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
        case 'V': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04};
        case 'W': return {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11};
        case 'X': return {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11};
        case 'Y': return {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04};
        case 'Z': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F};
        case ':': return {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00};
        case '.': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C};
        case '-': return {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
        case '+': return {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00};
        case '/': return {0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10};
        case '!': return {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04};
        case '(': return {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02};
        case ')': return {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08};
        case ' ':
        default:  return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    }
}

} // namespace

void ParticleSystem2D::clear() {
    particles_.clear();
}

void ParticleSystem2D::spawnBurst(Vec2 origin, int count, Color primary, Color secondary,
                                  float minSpeed, float maxSpeed,
                                  float minRadius, float maxRadius,
                                  float minLife, float maxLife) {
    if (count <= 0) return;

    auto& rng = particleRng();
    std::uniform_real_distribution<float> angleDist(0.0f, kTwoPi);
    std::uniform_real_distribution<float> speedDist(minSpeed, maxSpeed);
    std::uniform_real_distribution<float> radiusDist(minRadius, maxRadius);
    std::uniform_real_distribution<float> lifeDist(minLife, maxLife);
    std::uniform_real_distribution<float> mixDist(0.0f, 1.0f);

    particles_.reserve(particles_.size() + static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        float angle = angleDist(rng);
        float speed = speedDist(rng);
        float t = mixDist(rng);

        Color col{
            primary.r + (secondary.r - primary.r) * t,
            primary.g + (secondary.g - primary.g) * t,
            primary.b + (secondary.b - primary.b) * t,
            1.0f
        };

        Particle2D p;
        p.pos = origin;
        p.vel = {std::cos(angle) * speed, std::sin(angle) * speed};
        p.color = col;
        p.radius = radiusDist(rng);
        p.age = 0.0f;
        p.lifetime = std::max(0.05f, lifeDist(rng));
        particles_.push_back(p);
    }
}

void ParticleSystem2D::update(float dt, float gravityY, float drag) {
    if (dt <= 0.0f || particles_.empty()) return;

    const float damping = std::max(0.0f, 1.0f - drag * dt);
    for (auto& p : particles_) {
        p.age += dt;
        p.vel.x *= damping;
        p.vel.y = p.vel.y * damping + gravityY * dt;
        p.pos.x += p.vel.x * dt;
        p.pos.y += p.vel.y * dt;
    }

    std::erase_if(particles_, [](const Particle2D& p) {
        return p.age >= p.lifetime;
    });
}

void ParticleSystem2D::render(BatchRenderer2D& r) const {
    for (const auto& p : particles_) {
        float lifeRatio = std::clamp(p.age / p.lifetime, 0.0f, 1.0f);
        float easeOut = 1.0f - lifeRatio;
        Color col = p.color;
        col.a = easeOut;
        float rad = std::max(0.5f, p.radius * (0.4f + 0.6f * easeOut));
        r.addCircle(p.pos, rad, col, 10);
    }
}

void MotionTrail2D::clear() {
    nodes_.clear();
}

void MotionTrail2D::record(Vec2 pos, float radius, float lifetime) {
    if (!nodes_.empty()) {
        const auto& last = nodes_.back();
        float dist = std::hypot(pos.x - last.pos.x, pos.y - last.pos.y);
        if (dist < 2.0f) return;
    }

    constexpr std::size_t kMaxTrailNodes = 48;
    if (nodes_.size() >= kMaxTrailNodes) {
        nodes_.pop_front();
    }

    nodes_.push_back({pos, radius, 0.0f, std::max(0.04f, lifetime)});
}

void MotionTrail2D::update(float dt) {
    if (dt <= 0.0f || nodes_.empty()) return;

    for (auto& node : nodes_) {
        node.age += dt;
    }

    while (!nodes_.empty() && nodes_.front().age >= nodes_.front().lifetime) {
        nodes_.pop_front();
    }
}

void MotionTrail2D::render(BatchRenderer2D& r, Color headColor, Color tailColor) const {
    for (const auto& node : nodes_) {
        float t = std::clamp(node.age / node.lifetime, 0.0f, 1.0f);
        float fade = 1.0f - t;
        Color col{
            headColor.r + (tailColor.r - headColor.r) * t,
            headColor.g + (tailColor.g - headColor.g) * t,
            headColor.b + (tailColor.b - headColor.b) * t,
            fade * fade * 0.55f
        };
        float rad = std::max(1.0f, node.radius * (0.35f + 0.65f * fade));
        r.addCircle(node.pos, rad, col, 14);
    }
}

float BatchRenderer2D::measureTextWidth(std::string_view text, float pixelScale, float charSpacingPx) const {
    if (text.empty()) return 0.0f;
    const float glyphW = 5.0f * pixelScale;
    const float spacing = charSpacingPx * pixelScale;
    const float count = static_cast<float>(text.size());
    return count * glyphW + (count - 1.0f) * spacing;
}

void BatchRenderer2D::addText(std::string_view text, float x, float y, float pixelScale, Color col) {
    if (text.empty() || pixelScale <= 0.0f) return;

    constexpr float kCharSpacingPx = 1.0f;
    const float advance = (5.0f + kCharSpacingPx) * pixelScale;
    float cursorX = x;

    for (char ch : text) {
        if (ch == '\n') {
            cursorX = x;
            y += 9.0f * pixelScale;
            continue;
        }

        const Glyph5x7 glyph = glyphForChar(ch);
        for (int row = 0; row < 7; ++row) {
            uint8_t bits = glyph[static_cast<std::size_t>(row)];
            for (int colIdx = 0; colIdx < 5; ++colIdx) {
                uint8_t mask = static_cast<uint8_t>(1u << (4 - colIdx));
                if ((bits & mask) != 0) {
                    addRect(cursorX + static_cast<float>(colIdx) * pixelScale,
                            y + static_cast<float>(row) * pixelScale,
                            pixelScale,
                            pixelScale,
                            col);
                }
            }
        }
        cursorX += advance;
    }
}

bool BatchRenderer2D::init(const GLFunctions& gl, int width, int height) {
    gl_ = &gl;
    setViewport(width, height);

    GLuint vs = compileShader(GL_VERTEX_SHADER, kVertexShaderSrc);
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, kFragmentShaderSrc);
    if (!vs || !fs) return false;

    program_ = gl_->CreateProgram();
    gl_->AttachShader(program_, vs);
    gl_->AttachShader(program_, fs);
    gl_->LinkProgram(program_);

    GLint linked = 0;
    gl_->GetProgramiv(program_, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[1024];
        gl_->GetProgramInfoLog(program_, sizeof(log), nullptr, log);
        std::cerr << "Shader link error: " << log << "\n";
        gl_->DeleteShader(vs);
        gl_->DeleteShader(fs);
        return false;
    }

    gl_->DeleteShader(vs);
    gl_->DeleteShader(fs);

    projLoc_ = gl_->GetUniformLocation(program_, "uProjection");

    gl_->GenVertexArrays(1, &vao_);
    gl_->GenBuffers(1, &vbo_);

    gl_->BindVertexArray(vao_);
    gl_->BindBuffer(GL_ARRAY_BUFFER, vbo_);
    gl_->EnableVertexAttribArray(0);
    gl_->VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex2D),
                              reinterpret_cast<const void*>(offsetof(Vertex2D, x)));
    gl_->EnableVertexAttribArray(1);
    gl_->VertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex2D),
                              reinterpret_cast<const void*>(offsetof(Vertex2D, r)));
    gl_->BindBuffer(GL_ARRAY_BUFFER, 0);
    gl_->BindVertexArray(0);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    return true;
}

void BatchRenderer2D::shutdown() {
    if (!gl_) return;
    if (vbo_) gl_->DeleteBuffers(1, &vbo_);
    if (vao_) gl_->DeleteVertexArrays(1, &vao_);
    if (program_) gl_->DeleteProgram(program_);
    vbo_ = vao_ = program_ = 0;
}

void BatchRenderer2D::setViewport(int width, int height) {
    width_ = std::max(1, width);
    height_ = std::max(1, height);
    glViewport(0, 0, width_, height_);

    const float left = 0.0f;
    const float right = static_cast<float>(width_);
    const float bottom = static_cast<float>(height_);
    const float top = 0.0f;
    const float nearVal = -1.0f;
    const float farVal = 1.0f;

    ortho_[0] = 2.0f / (right - left);
    ortho_[1] = 0.0f;
    ortho_[2] = 0.0f;
    ortho_[3] = 0.0f;

    ortho_[4] = 0.0f;
    ortho_[5] = 2.0f / (top - bottom);
    ortho_[6] = 0.0f;
    ortho_[7] = 0.0f;

    ortho_[8] = 0.0f;
    ortho_[9] = 0.0f;
    ortho_[10] = -2.0f / (farVal - nearVal);
    ortho_[11] = 0.0f;

    ortho_[12] = -(right + left) / (right - left);
    ortho_[13] = -(top + bottom) / (top - bottom);
    ortho_[14] = -(farVal + nearVal) / (farVal - nearVal);
    ortho_[15] = 1.0f;
}

void BatchRenderer2D::beginFrame(Color clearColor) {
    vertices_.clear();
    glClearColor(clearColor.r, clearColor.g, clearColor.b, clearColor.a);
    glClear(GL_COLOR_BUFFER_BIT);
}

void BatchRenderer2D::addTri(Vec2 a, Vec2 b, Vec2 c, Color col) {
    vertices_.push_back({a.x, a.y, col.r, col.g, col.b, col.a});
    vertices_.push_back({b.x, b.y, col.r, col.g, col.b, col.a});
    vertices_.push_back({c.x, c.y, col.r, col.g, col.b, col.a});
}

void BatchRenderer2D::addRect(float x, float y, float w, float h, Color col) {
    Vec2 p0{x, y};
    Vec2 p1{x + w, y};
    Vec2 p2{x + w, y + h};
    Vec2 p3{x, y + h};
    addTri(p0, p1, p2, col);
    addTri(p0, p2, p3, col);
}

void BatchRenderer2D::addCircle(Vec2 center, float radius, Color col, int segments,
                                float scaleX, float scaleY, float rotRad) {
    const float cosR = std::cos(rotRad);
    const float sinR = std::sin(rotRad);

    auto transformPt = [&](float lx, float ly) -> Vec2 {
        float sx = lx * scaleX;
        float sy = ly * scaleY;
        float rx = sx * cosR - sy * sinR;
        float ry = sx * sinR + sy * cosR;
        return {center.x + rx, center.y + ry};
    };

    for (int i = 0; i < segments; ++i) {
        float a0 = kTwoPi * static_cast<float>(i) / static_cast<float>(segments);
        float a1 = kTwoPi * static_cast<float>(i + 1) / static_cast<float>(segments);
        Vec2 p0 = transformPt(std::cos(a0) * radius, std::sin(a0) * radius);
        Vec2 p1 = transformPt(std::cos(a1) * radius, std::sin(a1) * radius);
        addTri(center, p0, p1, col);
    }
}

void BatchRenderer2D::addParticles(const ParticleSystem2D& particles) {
    particles.render(*this);
}

void BatchRenderer2D::addMotionTrail(const MotionTrail2D& trail, Color headColor, Color tailColor) {
    trail.render(*this, headColor, tailColor);
}

void BatchRenderer2D::flush() {
    if (vertices_.empty()) return;
    gl_->UseProgram(program_);
    gl_->UniformMatrix4fv(projLoc_, 1, GL_FALSE, ortho_.data());

    gl_->BindVertexArray(vao_);
    gl_->BindBuffer(GL_ARRAY_BUFFER, vbo_);
    gl_->BufferData(GL_ARRAY_BUFFER,
                    static_cast<GLsizeiptr>(vertices_.size() * sizeof(Vertex2D)),
                    vertices_.data(),
                    GL_DYNAMIC_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(vertices_.size()));
    gl_->BindBuffer(GL_ARRAY_BUFFER, 0);
    gl_->BindVertexArray(0);
}

GLuint BatchRenderer2D::compileShader(GLenum type, const char* src) {
    GLuint sh = gl_->CreateShader(type);
    gl_->ShaderSource(sh, 1, &src, nullptr);
    gl_->CompileShader(sh);
    GLint ok = 0;
    gl_->GetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024];
        gl_->GetShaderInfoLog(sh, sizeof(log), nullptr, log);
        std::cerr << "Shader compile error: " << log << "\n";
        gl_->DeleteShader(sh);
        return 0;
    }
    return sh;
}