#include "game.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr float kPi = 3.14159265358979323846f;

int wrapCoord(int val, int limit) {
    if (limit <= 0) return 0;
    int m = val % limit;
    return (m < 0) ? (m + limit) : m;
}

float normalizeAngle(float rad) {
    while (rad > kPi) rad -= 2.0f * kPi;
    while (rad < -kPi) rad += 2.0f * kPi;
    return rad;
}

void addThickSegment(BatchRenderer2D& r, Vec2 a, Vec2 b, float halfThickA, float halfThickB, Color col) {
    float dx = b.x - a.x;
    float dy = b.y - a.y;
    float len = std::hypot(dx, dy);
    if (len < 1e-4f) return;

    float nx = -dy / len;
    float ny = dx / len;

    Vec2 aLeft{a.x + nx * halfThickA, a.y + ny * halfThickA};
    Vec2 aRight{a.x - nx * halfThickA, a.y - ny * halfThickA};
    Vec2 bLeft{b.x + nx * halfThickB, b.y + ny * halfThickB};
    Vec2 bRight{b.x - nx * halfThickB, b.y - ny * halfThickB};

    r.addTri(aLeft, bLeft, bRight, col);
    r.addTri(aLeft, bRight, aRight, col);
}

void drawEffectMeter(BatchRenderer2D& r, float x, float y, float w, float h, float ratio, Color fillCol) {
    float clamped = std::clamp(ratio, 0.0f, 1.0f);
    r.addRect(x, y, w, h, {0.18f, 0.20f, 0.24f, 1.0f});
    r.addRect(x, y, w * clamped, h, fillCol);
}

void drawHealthHeart(BatchRenderer2D& r, float cx, float cy, float size, Color col) {
    const float lobeR = size * 0.30f;
    const float lobeY = cy - size * 0.10f;
    const float lobeDx = size * 0.25f;

    r.addCircle({cx - lobeDx, lobeY}, lobeR, col, 14);
    r.addCircle({cx + lobeDx, lobeY}, lobeR, col, 14);
    r.addCircle({cx, cy - size * 0.02f}, lobeR * 0.92f, col, 14);

    const float tipY = cy + size * 0.46f;
    r.addTri({cx - lobeR * 1.04f, lobeY + lobeR * 0.15f},
             {cx + lobeR * 1.04f, lobeY + lobeR * 0.15f},
             {cx, tipY}, col);
}

std::string formatSeconds1(float sec) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%.1FS", std::max(0.0f, sec));
    return std::string(buf);
}

bool isWrappedJump(GridPos a, GridPos b) {
    return std::abs(b.x - a.x) > 1 || std::abs(b.y - a.y) > 1;
}

} // namespace

fs::path SnakeGame::resolveHighScorePath() {
    if (const char* xdgData = std::getenv("XDG_DATA_HOME"); xdgData && *xdgData) {
        return fs::path(xdgData) / "snake_game" / "highscore.txt";
    }
    if (const char* home = std::getenv("HOME"); home && *home) {
        return fs::path(home) / ".local" / "share" / "snake_game" / "highscore.txt";
    }
    return fs::path("snake_highscore.txt");
}

int SnakeGame::loadHighScore() const {
    std::ifstream in(highScorePath_);
    if (!in.is_open()) {
        return 0;
    }
    int parsed = 0;
    if (!(in >> parsed) || parsed < 0) {
        return 0;
    }
    return parsed;
}

void SnakeGame::saveHighScore() const {
    std::error_code ec;
    if (highScorePath_.has_parent_path()) {
        fs::create_directories(highScorePath_.parent_path(), ec);
    }
    std::ofstream out(highScorePath_, std::ios::trunc);
    if (!out.is_open()) {
        std::cerr << "[Warning] Could not write high score to " << highScorePath_ << "\n";
        return;
    }
    out << highScore_ << "\n";
}

void SnakeGame::resetHighScore() {
    highScore_ = 0;
    std::error_code ec;
    if (!highScorePath_.empty() && fs::exists(highScorePath_, ec)) {
        if (!fs::remove(highScorePath_, ec) || ec) {
            std::cerr << "[Warning] Could not remove high score file " << highScorePath_
                      << ": " << ec.message() << "\n";
        }
    }
    emitFeedback(SoundCue::HighScoreReset, highScorePath_.string().c_str());
}

SnakeGame::SnakeGame(int gridCols, int gridRows, int viewportWidth, int viewportHeight)
    : minCols_(std::max(12, gridCols)),
      minRows_(std::max(10, gridRows)),
      cols_(std::max(12, gridCols)),
      rows_(std::max(10, gridRows)),
      highScorePath_(resolveHighScorePath()),
      rng_(std::random_device{}()) {
    highScore_ = loadHighScore();
    setViewportSize(viewportWidth, viewportHeight);
    reset();
}

void SnakeGame::setViewportSize(int width, int height) {
    const float prevOffsetX = offsetX_;
    const float prevOffsetY = offsetY_;
    const float prevBoardW = std::max(1.0f, static_cast<float>(cols_) * cell_);
    const float prevBoardH = std::max(1.0f, static_cast<float>(rows_) * cell_);

    viewportW_ = std::max(1, width);
    viewportH_ = std::max(1, height);
    recomputeLayout();
    clampEntitiesToGrid(prevOffsetX, prevOffsetY, prevBoardW, prevBoardH);
}

void SnakeGame::recomputeLayout() {
    const float vw = static_cast<float>(viewportW_);
    const float vh = static_cast<float>(viewportH_);

    const float padX = std::max(16.0f, vw * 0.025f);
    const float topHudSpace = std::max(44.0f, vh * 0.07f);
    const float bottomHudSpace = std::max(36.0f, vh * 0.055f);

    const float availW = std::max(120.0f, vw - padX * 2.0f);
    const float availH = std::max(120.0f, vh - topHudSpace - bottomHudSpace);

    const float baseScale = std::clamp(std::min(vw / 1280.0f, vh / 720.0f), 0.75f, 1.35f);
    const float targetTilePx = 24.0f * baseScale;

    const int desiredCols = static_cast<int>(std::floor(availW / std::max(12.0f, targetTilePx)));
    const int desiredRows = static_cast<int>(std::floor(availH / std::max(12.0f, targetTilePx)));

    cols_ = std::clamp(desiredCols, minCols_, 96);
    rows_ = std::clamp(desiredRows, minRows_, 72);

    const float cellFromW = availW / static_cast<float>(std::max(1, cols_));
    const float cellFromH = availH / static_cast<float>(std::max(1, rows_));
    cell_ = std::max(10.0f, std::min(cellFromW, cellFromH));

    const float boardW = cell_ * static_cast<float>(cols_);
    const float boardH = cell_ * static_cast<float>(rows_);

    offsetX_ = (vw - boardW) * 0.5f;
    const float freeVert = std::max(0.0f, availH - boardH);
    offsetY_ = topHudSpace + freeVert * 0.5f;

    uiScale_ = std::clamp(cell_ / 32.0f, 0.75f, 2.2f);
}

void SnakeGame::clampEntitiesToGrid(float prevOffsetX,
                                    float prevOffsetY,
                                    float prevBoardW,
                                    float prevBoardH) {
    if (cols_ <= 0 || rows_ <= 0) return;

    for (auto& seg : snake_) {
        seg.prevGrid.x = std::clamp(seg.prevGrid.x, 0, cols_ - 1);
        seg.prevGrid.y = std::clamp(seg.prevGrid.y, 0, rows_ - 1);
        seg.currGrid.x = std::clamp(seg.currGrid.x, 0, cols_ - 1);
        seg.currGrid.y = std::clamp(seg.currGrid.y, 0, rows_ - 1);
    }

    if (fruit_.pos.x < 0 || fruit_.pos.x >= cols_ ||
        fruit_.pos.y < 0 || fruit_.pos.y >= rows_) {
        spawnFruit();
    }

    const float boardW = static_cast<float>(cols_) * cell_;
    const float boardH = static_cast<float>(rows_) * cell_;
    const float minX = offsetX_ + 4.0f;
    const float maxX = std::max(minX, offsetX_ + boardW - 4.0f);
    const float minY = offsetY_ + 4.0f;
    const float maxY = std::max(minY, offsetY_ + boardH - 4.0f);

    for (auto& popup : scorePopups_) {
        const float normX = std::clamp((popup.pos.x - prevOffsetX) / prevBoardW, 0.0f, 1.0f);
        const float normY = std::clamp((popup.pos.y - prevOffsetY) / prevBoardH, 0.0f, 1.0f);
        popup.pos.x = std::clamp(offsetX_ + normX * boardW, minX, maxX);
        popup.pos.y = std::clamp(offsetY_ + normY * boardH, minY, maxY);
        popup.vy = -42.0f * uiScale_ * (1.0f - std::clamp(popup.age / popup.duration, 0.0f, 1.0f) * 0.65f);
    }
}

void SnakeGame::reset() {
    snake_.clear();
    dirQueue_.clear();
    particles_.clear();
    boostTrail_.clear();
    scorePopups_.clear();

    int midX = cols_ / 2;
    int midY = rows_ / 2;
    for (int i = 0; i < 4; ++i) {
        GridPos p{midX - i, midY};
        snake_.push_back({p, p, 0.0f});
    }

    currentDir_ = Direction::Right;
    bananaBoostTimer_ = 0.0f;
    orangeSlowTimer_ = 0.0f;
    grapeDoubleScoreTimer_ = 0.0f;
    tickAccumulator_ = 0.0f;
    totalTime_ = 0.0f;
    slitherPhase_ = 0.0f;
    headYaw_ = 0.0f;
    headYawInitialized_ = false;
    score_ = 0;
    healthMultiplier_ = 1;
    paused_ = false;
    gameOver_ = false;
    ateFruitThisStep_ = false;
    lastEatenFruit_ = FruitType::Apple;
    spawnFruit();
    std::cout << "[Event] Game started / reset (Grid: " << cols_ << "x" << rows_
              << " | Border: " << (wrapMode_ ? "WRAP 1.0x" : "SOLID +25%")
              << " | Health Mult: x" << healthMultiplier_
              << " | High Score: " << highScore_ << ")\n";
}

int SnakeGame::applyBorderScoreModifier(int pts) const {
    if (pts <= 0) return pts;
    if (wrapMode_) {
        return pts;
    }
    return std::max(pts + 1, (pts * 5 + 3) / 4);
}

void SnakeGame::addScorePoints(int pts) {
    if (pts <= 0) return;
    score_ += pts;

    const int nextHealthMult = 1 + (score_ / kHealthMultiplierStepScore);
    if (nextHealthMult > healthMultiplier_) {
        healthMultiplier_ = nextHealthMult;
        std::cout << "[Event] Health multiplier increased to x" << healthMultiplier_
                  << " at Score: " << score_ << "\n";
    }

    if (score_ > highScore_) {
        highScore_ = score_;
        saveHighScore();
    }
}

void SnakeGame::togglePause() {
    if (gameOver_) return;
    paused_ = !paused_;
    emitFeedback(SoundCue::PauseToggle, paused_ ? "Paused" : "Resumed");
}

void SnakeGame::toggleWrapMode() {
    wrapMode_ = !wrapMode_;
    emitFeedback(SoundCue::ModeToggle, wrapMode_ ? "WRAP (1.0x score)" : "SOLID (+25% score)");
}

void SnakeGame::queueDirection(Direction nextDir) {
    if (gameOver_ || paused_) return;
    Direction referenceDir = dirQueue_.empty() ? currentDir_ : dirQueue_.back();
    if (!isOpposite(referenceDir, nextDir) && referenceDir != nextDir && dirQueue_.size() < 2) {
        dirQueue_.push_back(nextDir);
    }
}

float SnakeGame::currentTickInterval() const {
    if (bananaBoostTimer_ > 0.0f) {
        return kBananaBoostTickInterval;
    }
    if (orangeSlowTimer_ > 0.0f) {
        return kOrangeSlowTickInterval;
    }
    return kBaseTickInterval;
}

const char* SnakeGame::fruitName(FruitType t) {
    switch (t) {
        case FruitType::Apple:      return "Apple";
        case FruitType::Banana:     return "Banana";
        case FruitType::Grape:      return "Grape";
        case FruitType::Cherry:     return "Cherry";
        case FruitType::Orange:     return "Orange";
        case FruitType::Strawberry: return "Strawberry";
        case FruitType::Watermelon: return "Watermelon";
        case FruitType::Lemon:      return "Lemon";
        case FruitType::Blueberry:  return "Blueberry";
        case FruitType::Pineapple:  return "Pineapple";
    }
    return "Fruit";
}

void SnakeGame::emitFeedback(SoundCue cue, const char* detail) const {
    switch (cue) {
        case SoundCue::EatFruit:
            std::cout << "[Event] Ate " << (detail ? detail : "fruit")
                      << " | Score: " << score_
                      << " | High: " << highScore_ << "\n";
            break;
        case SoundCue::BoostStart:
            std::cout << "[Event] Speed boost active (" << (detail ? detail : "effect") << ")\n";
            break;
        case SoundCue::GameOver:
            std::cout << "[Event] Game Over (" << (detail ? detail : "collision")
                      << ") | Final Score: " << score_
                      << " | High Score: " << highScore_ << "\n";
            break;
        case SoundCue::PauseToggle:
            std::cout << "[Event] " << (detail ? detail : "Pause toggled")
                      << " | Score: " << score_ << "\n";
            break;
        case SoundCue::ModeToggle:
            std::cout << "[Event] Border mode: " << (detail ? detail : "toggled") << "\n";
            break;
        case SoundCue::HighScoreReset:
            std::cout << "[Event] High score reset to 0 (Cleared: "
                      << (detail ? detail : "none") << ")\n";
            break;
    }
}

Vec2 SnakeGame::cellCenter(GridPos pos) const {
    return {
        offsetX_ + (static_cast<float>(pos.x) + 0.5f) * cell_,
        offsetY_ + (static_cast<float>(pos.y) + 0.5f) * cell_
    };
}

Vec2 SnakeGame::sampleSpinePos(float spineParam, float alpha) const {
    if (snake_.empty()) {
        return {offsetX_, offsetY_};
    }

    const float clamped = std::clamp(spineParam, 0.0f, static_cast<float>(snake_.size() - 1));
    const std::size_t idx0 = static_cast<std::size_t>(std::floor(clamped));
    const std::size_t idx1 = std::min(snake_.size() - 1, idx0 + 1);
    const float frac = clamped - static_cast<float>(idx0);

    auto segGridPos = [&](std::size_t sIdx) -> Vec2 {
        const auto& seg = snake_[sIdx];
        if (isWrappedJump(seg.prevGrid, seg.currGrid)) {
            return {static_cast<float>(seg.currGrid.x), static_cast<float>(seg.currGrid.y)};
        }
        float gx = static_cast<float>(seg.prevGrid.x) +
                   static_cast<float>(seg.currGrid.x - seg.prevGrid.x) * alpha;
        float gy = static_cast<float>(seg.prevGrid.y) +
                   static_cast<float>(seg.currGrid.y - seg.prevGrid.y) * alpha;
        return {gx, gy};
    };

    Vec2 p0 = segGridPos(idx0);
    Vec2 p1 = segGridPos(idx1);

    if (std::abs(p1.x - p0.x) > 1.5f || std::abs(p1.y - p0.y) > 1.5f) {
        return {
            offsetX_ + (p0.x + 0.5f) * cell_,
            offsetY_ + (p0.y + 0.5f) * cell_
        };
    }

    float gx = p0.x + (p1.x - p0.x) * frac;
    float gy = p0.y + (p1.y - p0.y) * frac;
    return {offsetX_ + (gx + 0.5f) * cell_, offsetY_ + (gy + 0.5f) * cell_};
}

Vec2 SnakeGame::interpolatedHeadPos() const {
    if (snake_.empty()) {
        return {offsetX_, offsetY_};
    }
    const float interval = currentTickInterval();
    const float alpha = gameOver_ ? 1.0f : std::clamp(tickAccumulator_ / interval, 0.0f, 1.0f);
    return sampleSpinePos(0.0f, alpha);
}

void SnakeGame::spawnFruitBurst(GridPos pos, FruitType type) {
    Vec2 origin = cellCenter(pos);
    switch (type) {
        case FruitType::Apple:
            particles_.spawnBurst(origin, 18,
                                  {0.92f, 0.18f, 0.20f, 1.0f},
                                  {0.35f, 0.85f, 0.32f, 1.0f});
            break;
        case FruitType::Grape:
            particles_.spawnBurst(origin, 22,
                                  {0.62f, 0.24f, 0.86f, 1.0f},
                                  {0.84f, 0.52f, 0.98f, 1.0f});
            break;
        case FruitType::Banana:
            particles_.spawnBurst(origin, 22,
                                  {0.99f, 0.84f, 0.12f, 1.0f},
                                  {1.00f, 0.96f, 0.58f, 1.0f});
            break;
        case FruitType::Cherry:
            particles_.spawnBurst(origin, 28,
                                  {0.90f, 0.10f, 0.24f, 1.0f},
                                  {1.00f, 0.45f, 0.55f, 1.0f},
                                  70.0f, 230.0f, 3.0f, 7.0f, 0.40f, 0.80f);
            break;
        case FruitType::Orange:
            particles_.spawnBurst(origin, 20,
                                  {0.98f, 0.52f, 0.08f, 1.0f},
                                  {1.00f, 0.78f, 0.24f, 1.0f});
            break;
        case FruitType::Strawberry:
            particles_.spawnBurst(origin, 22,
                                  {0.94f, 0.16f, 0.28f, 1.0f},
                                  {0.26f, 0.82f, 0.34f, 1.0f});
            break;
        case FruitType::Watermelon:
            particles_.spawnBurst(origin, 28,
                                  {0.92f, 0.20f, 0.28f, 1.0f},
                                  {0.18f, 0.68f, 0.24f, 1.0f},
                                  70.0f, 230.0f, 3.0f, 7.0f, 0.40f, 0.80f);
            break;
        case FruitType::Lemon:
            particles_.spawnBurst(origin, 20,
                                  {0.98f, 0.90f, 0.18f, 1.0f},
                                  {1.00f, 0.98f, 0.64f, 1.0f});
            break;
        case FruitType::Blueberry:
            particles_.spawnBurst(origin, 18,
                                  {0.22f, 0.36f, 0.88f, 1.0f},
                                  {0.58f, 0.74f, 1.00f, 1.0f});
            break;
        case FruitType::Pineapple:
            particles_.spawnBurst(origin, 28,
                                  {0.98f, 0.76f, 0.14f, 1.0f},
                                  {0.24f, 0.78f, 0.30f, 1.0f},
                                  70.0f, 230.0f, 3.0f, 7.0f, 0.40f, 0.80f);
            break;
    }
}

void SnakeGame::update(float dt) {
    ateFruitThisStep_ = false;
    if (gameOver_ || paused_) return;

    totalTime_ += dt;
    float slitherSpeed = (bananaBoostTimer_ > 0.0f) ? 14.5f
                       : (orangeSlowTimer_ > 0.0f) ? 7.5f
                                                   : 10.5f;
    slitherPhase_ += dt * slitherSpeed;

    particles_.update(dt);
    boostTrail_.update(dt);

    for (auto& popup : scorePopups_) {
        popup.age += dt;
        popup.pos.y += popup.vy * dt;
        popup.vy *= std::pow(0.35f, dt);
    }
    scorePopups_.erase(
        std::remove_if(scorePopups_.begin(), scorePopups_.end(),
                       [](const ScorePopup& p) { return p.age >= p.duration; }),
        scorePopups_.end());

    for (auto& seg : snake_) {
        if (seg.popTimer > 0.0f) {
            seg.popTimer = std::max(0.0f, seg.popTimer - dt * 3.5f);
        }
    }
    fruit_.spawnAnim = std::min(1.0f, fruit_.spawnAnim + dt * 4.0f);

    if (bananaBoostTimer_ > 0.0f) {
        bananaBoostTimer_ = std::max(0.0f, bananaBoostTimer_ - dt);
    }
    if (orangeSlowTimer_ > 0.0f) {
        orangeSlowTimer_ = std::max(0.0f, orangeSlowTimer_ - dt);
    }
    if (grapeDoubleScoreTimer_ > 0.0f) {
        grapeDoubleScoreTimer_ = std::max(0.0f, grapeDoubleScoreTimer_ - dt);
    }

    const float interval = currentTickInterval();
    tickAccumulator_ += dt;
    while (tickAccumulator_ >= interval) {
        tickAccumulator_ -= interval;
        stepGrid();
        if (gameOver_) break;
    }

    if (!gameOver_ && bananaBoostTimer_ > 0.0f) {
        boostTrail_.record(interpolatedHeadPos(), cell_ * 0.34f, 0.24f);
    }
}

void SnakeGame::renderScorePopups(BatchRenderer2D& r, float boardW, float boardH) const {
    const float popupScale = std::max(1.45f, 1.85f * uiScale_);
    for (const auto& popup : scorePopups_) {
        const float t = std::clamp(popup.age / popup.duration, 0.0f, 1.0f);
        const float fade = 1.0f - (t * t);
        const float textW = r.measureTextWidth(popup.text, popupScale);
        const float drawX = std::clamp(popup.pos.x - textW * 0.5f,
                                       offsetX_ + 4.0f,
                                       std::max(offsetX_ + 4.0f, offsetX_ + boardW - textW - 4.0f));
        const float drawY = std::clamp(popup.pos.y,
                                       offsetY_ + 4.0f,
                                       std::max(offsetY_ + 4.0f, offsetY_ + boardH - 18.0f * uiScale_));
        r.addText(popup.text, drawX, drawY, popupScale,
                  {popup.col.r, popup.col.g, popup.col.b, popup.col.a * fade});
    }
}

void SnakeGame::render(BatchRenderer2D& r) const {
    const float boardW = static_cast<float>(cols_) * cell_;
    const float boardH = static_cast<float>(rows_) * cell_;
    const float frameThick = std::max(3.0f, 4.0f * uiScale_);

    Color borderCol = wrapMode_
        ? Color{0.24f, 0.68f, 0.88f, 1.0f}
        : Color{0.88f, 0.54f, 0.20f, 1.0f};
    r.addRect(offsetX_ - frameThick, offsetY_ - frameThick,
              boardW + frameThick * 2.0f, boardH + frameThick * 2.0f, borderCol);

    r.addRect(offsetX_, offsetY_, boardW, boardH, {0.11f, 0.14f, 0.17f, 1.0f});

    renderFruit(r, fruit_);
    r.addMotionTrail(boostTrail_,
                     {1.00f, 0.90f, 0.24f, 1.0f},
                     {0.98f, 0.56f, 0.08f, 1.0f});

    const std::size_t n = snake_.size();
    if (n > 0) {
        const float interval = currentTickInterval();
        const float alpha = gameOver_ ? 1.0f : std::clamp(tickAccumulator_ / interval, 0.0f, 1.0f);
        const float maxSpine = static_cast<float>(n - 1);
        const int samples = std::max(16, static_cast<int>(n) * 6);

        struct SpineNode {
            Vec2 pos;
            Vec2 tangent;
            float radius;
            float tNorm;
        };

        std::vector<SpineNode> nodes(static_cast<std::size_t>(samples + 1));
        const float eps = 0.04f;

        for (int s = 0; s <= samples; ++s) {
            float u = static_cast<float>(s) / static_cast<float>(samples);
            float param = u * maxSpine;
            Vec2 rawPos = sampleSpinePos(param, alpha);

            Vec2 ahead = sampleSpinePos(std::max(0.0f, param - eps), alpha);
            Vec2 behind = sampleSpinePos(std::min(maxSpine, param + eps), alpha);
            float tx = ahead.x - behind.x;
            float ty = ahead.y - behind.y;
            float tLen = std::hypot(tx, ty);
            Vec2 tangent = (tLen > 1e-4f) ? Vec2{tx / tLen, ty / tLen} : dirVector(currentDir_);
            Vec2 normal{-tangent.y, tangent.x};

            float endEnvelope = std::sin(std::clamp(u, 0.0f, 1.0f) * kPi);
            float waveAmp = cell_ * 0.13f * (0.25f + 0.75f * endEnvelope);
            float slitherOffset = std::sin(slitherPhase_ - u * maxSpine * 1.15f) * waveAmp;

            Vec2 slitherPos{
                rawPos.x + normal.x * slitherOffset,
                rawPos.y + normal.y * slitherOffset
            };

            float segFloat = param;
            std::size_t s0 = static_cast<std::size_t>(std::min(maxSpine, std::floor(segFloat)));
            std::size_t s1 = std::min(n - 1, s0 + 1);
            float sFrac = segFloat - static_cast<float>(s0);
            float pop0 = std::sin(snake_[s0].popTimer * kPi);
            float pop1 = std::sin(snake_[s1].popTimer * kPi);
            float popBoost = (pop0 + (pop1 - pop0) * sFrac) * 0.18f;

            float neckBlend = 1.0f;
            if (u < 0.16f) {
                float neckT = u / 0.16f;
                neckBlend = 1.08f - 0.10f * std::sin(neckT * kPi * 0.5f);
            } else if (u > 0.72f) {
                float tailT = (u - 0.72f) / 0.28f;
                neckBlend = std::max(0.24f, 1.0f - 0.76f * tailT * tailT);
            } else {
                neckBlend = 0.98f - 0.08f * ((u - 0.16f) / 0.56f);
            }

            float radius = cell_ * 0.40f * neckBlend * (1.0f + popBoost);
            nodes[static_cast<std::size_t>(s)] = {slitherPos, tangent, radius, u};
        }

        for (int s = samples; s >= 1; --s) {
            const SpineNode& curr = nodes[static_cast<std::size_t>(s)];
            const SpineNode& prev = nodes[static_cast<std::size_t>(s - 1)];

            if (std::hypot(curr.pos.x - prev.pos.x, curr.pos.y - prev.pos.y) > cell_ * 2.5f) {
                continue;
            }

            float midU = 0.5f * (curr.tNorm + prev.tNorm);
            int bandIdx = static_cast<int>(midU * static_cast<float>(std::max<std::size_t>(4, n)));

            Color segCol = (bandIdx % 2 == 0)
                ? Color{0.15f, 0.69f, 0.31f, 1.0f}
                : Color{0.23f, 0.78f, 0.35f, 1.0f};

            if (bananaBoostTimer_ > 0.0f) {
                float pulse = 0.5f + 0.5f * std::sin(totalTime_ * 18.0f - midU * 9.0f);
                segCol.r = std::min(1.0f, segCol.r + 0.45f * pulse);
                segCol.g = std::min(1.0f, segCol.g + 0.12f * pulse);
            } else if (orangeSlowTimer_ > 0.0f) {
                float pulse = 0.5f + 0.5f * std::sin(totalTime_ * 8.0f - midU * 7.0f);
                segCol.b = std::min(1.0f, segCol.b + 0.42f * pulse);
                segCol.g = std::min(1.0f, segCol.g + 0.14f * pulse);
            }

            if (grapeDoubleScoreTimer_ > 0.0f && (bandIdx % 3 == 0)) {
                segCol.r = std::min(1.0f, segCol.r + 0.25f);
                segCol.b = std::min(1.0f, segCol.b + 0.35f);
            }

            addThickSegment(r, curr.pos, prev.pos, curr.radius, prev.radius, segCol);
            r.addCircle(prev.pos, prev.radius, segCol, 16);

            if (midU > 0.12f && midU < 0.88f && (s % 5 == 0)) {
                Color spotCol{
                    std::min(1.0f, segCol.r * 0.72f),
                    std::min(1.0f, segCol.g * 0.78f),
                    std::min(1.0f, segCol.b * 0.75f + 0.04f),
                    1.0f
                };
                r.addCircle(prev.pos, prev.radius * 0.44f, spotCol, 12);
            }
        }

        const SpineNode& headNode = nodes.front();
        Color headCol{0.21f, 0.84f, 0.37f, 1.0f};
        if (bananaBoostTimer_ > 0.0f) {
            float pulse = 0.5f + 0.5f * std::sin(totalTime_ * 18.0f);
            headCol.r = std::min(1.0f, headCol.r + 0.40f * pulse);
            headCol.g = std::min(1.0f, headCol.g + 0.10f * pulse);
        } else if (orangeSlowTimer_ > 0.0f) {
            float pulse = 0.5f + 0.5f * std::sin(totalTime_ * 8.0f);
            headCol.b = std::min(1.0f, headCol.b + 0.40f * pulse);
            headCol.g = std::min(1.0f, headCol.g + 0.12f * pulse);
        }
        if (grapeDoubleScoreTimer_ > 0.0f) {
            headCol.r = std::min(1.0f, headCol.r + 0.18f);
            headCol.b = std::min(1.0f, headCol.b + 0.25f);
        }

        float headPop = 1.0f + std::sin(snake_.front().popTimer * kPi) * 0.14f;
        float baseHeadR = cell_ * 0.48f * headPop;
        renderHead(r, headNode.pos, baseHeadR, headNode.tangent, headCol);
    }

    r.addParticles(particles_);
    renderScorePopups(r, boardW, boardH);
    renderHud(r, boardW, boardH);

    if (paused_ && !gameOver_) {
        renderPauseOverlay(r, boardW, boardH);
    }

    if (gameOver_) {
        renderGameOverOverlay(r, boardW, boardH);
    }
}

bool SnakeGame::isOpposite(Direction a, Direction b) {
    return (a == Direction::Up && b == Direction::Down) ||
           (a == Direction::Down && b == Direction::Up) ||
           (a == Direction::Left && b == Direction::Right) ||
           (a == Direction::Right && b == Direction::Left);
}

Vec2 SnakeGame::dirVector(Direction d) {
    switch (d) {
        case Direction::Up:    return {0.0f, -1.0f};
        case Direction::Down:  return {0.0f, 1.0f};
        case Direction::Left:  return {-1.0f, 0.0f};
        case Direction::Right: return {1.0f, 0.0f};
    }
    return {1.0f, 0.0f};
}

int SnakeGame::baseFruitPoints(FruitType t) {
    switch (t) {
        case FruitType::Apple:      return 10;
        case FruitType::Banana:     return 20;
        case FruitType::Grape:      return 20;
        case FruitType::Cherry:     return 25;
        case FruitType::Orange:     return 15;
        case FruitType::Strawberry: return 15;
        case FruitType::Watermelon: return 30;
        case FruitType::Lemon:      return 15;
        case FruitType::Blueberry:  return 10;
        case FruitType::Pineapple:  return 35;
    }
    return 10;
}

void SnakeGame::applyFruitEffect(FruitType type) {
    int segmentsToAdd = 1;
    float popStrength = 1.0f;

    switch (type) {
        case FruitType::Apple:
            bananaBoostTimer_ = 0.0f;
            break;
        case FruitType::Banana:
            bananaBoostTimer_ = kBananaBoostDuration;
            orangeSlowTimer_ = 0.0f;
            emitFeedback(SoundCue::BoostStart, "Banana 4.5s");
            break;
        case FruitType::Grape:
            grapeDoubleScoreTimer_ = kGrapeDoubleScoreDuration;
            break;
        case FruitType::Cherry:
            segmentsToAdd = 2;
            popStrength = 1.4f;
            break;
        case FruitType::Orange:
            orangeSlowTimer_ = kOrangeSlowDuration;
            bananaBoostTimer_ = 0.0f;
            break;
        case FruitType::Strawberry:
            popStrength = 1.15f;
            break;
        case FruitType::Watermelon:
            segmentsToAdd = 2;
            popStrength = 1.35f;
            bananaBoostTimer_ = 0.0f;
            orangeSlowTimer_ = 0.0f;
            break;
        case FruitType::Lemon:
            bananaBoostTimer_ = 0.0f;
            orangeSlowTimer_ = 0.0f;
            break;
        case FruitType::Blueberry:
            popStrength = 1.05f;
            break;
        case FruitType::Pineapple:
            segmentsToAdd = 2;
            popStrength = 1.4f;
            bananaBoostTimer_ = kBananaBoostDuration;
            orangeSlowTimer_ = 0.0f;
            emitFeedback(SoundCue::BoostStart, "Pineapple 4.5s");
            break;
    }

    GridPos tailPrev = snake_.back().prevGrid;
    GridPos tailCurr = snake_.back().currGrid;
    for (int s = 0; s < segmentsToAdd; ++s) {
        snake_.push_back({tailPrev, tailCurr, popStrength});
    }

    for (auto& seg : snake_) {
        seg.popTimer = popStrength;
    }

    const bool hasDoubleScore = (grapeDoubleScoreTimer_ > 0.0f && type != FruitType::Grape);
    const bool hasSolidBonus = (!wrapMode_);

    int pts = baseFruitPoints(type);
    if (hasDoubleScore) {
        pts *= 2;
    }
    pts = applyBorderScoreModifier(pts);
    addScorePoints(pts);

    std::string label = "+" + std::to_string(pts);
    if (hasDoubleScore || hasSolidBonus) {
        label += " (";
        if (hasDoubleScore) {
            label += "2X";
        }
        if (hasSolidBonus) {
            if (hasDoubleScore) {
                label += " ";
            }
            label += "+25%";
        }
        label += ")";
    }

    Color popupCol{0.96f, 0.98f, 0.96f, 1.0f};
    if (hasDoubleScore) {
        popupCol = {0.84f, 0.56f, 1.0f, 1.0f};
    } else if (hasSolidBonus) {
        popupCol = {1.0f, 0.78f, 0.36f, 1.0f};
    }

    Vec2 popupPos = cellCenter(snake_.front().currGrid);
    popupPos.y -= cell_ * 0.35f;
    scorePopups_.push_back({label, popupPos, -42.0f * uiScale_, 0.0f, 0.95f, popupCol});

    ateFruitThisStep_ = true;
    lastEatenFruit_ = type;
    emitFeedback(SoundCue::EatFruit, fruitName(type));
}

void SnakeGame::stepGrid() {
    if (!dirQueue_.empty()) {
        currentDir_ = dirQueue_.front();
        dirQueue_.pop_front();
    }

    Vec2 dv = dirVector(currentDir_);
    GridPos nextHead{snake_.front().currGrid.x + static_cast<int>(dv.x),
        snake_.front().currGrid.y + static_cast<int>(dv.y)};

        bool hitCollision = false;
        const char* collisionReason = nullptr;

        if (nextHead.x < 0 || nextHead.x >= cols_ || nextHead.y < 0 || nextHead.y >= rows_) {
            if (wrapMode_) {
                nextHead.x = wrapCoord(nextHead.x, cols_);
                nextHead.y = wrapCoord(nextHead.y, rows_);
            } else {
                hitCollision = true;
                collisionReason = "Wall hit";
            }
        }

        bool willEat = (!hitCollision && nextHead == fruit_.pos);

        if (!hitCollision) {
            std::size_t limit = willEat ? snake_.size() : snake_.size() - 1;
            for (std::size_t i = 0; i < limit; ++i) {
                if (snake_[i].currGrid == nextHead) {
                    hitCollision = true;
                    collisionReason = "Self collision";
                    break;
                }
            }
        }

        if (hitCollision) {
            if (healthMultiplier_ > 1) {
                --healthMultiplier_;
                dirQueue_.clear();
                currentDir_ = Direction::Right;
                bananaBoostTimer_ = 0.0f;
                orangeSlowTimer_ = 0.0f;
                tickAccumulator_ = 0.0f;
                headYaw_ = 0.0f;
                headYawInitialized_ = false;

                const int midX = std::clamp(cols_ / 2, 3, std::max(3, cols_ - 1));
                const int midY = std::clamp(rows_ / 2, 0, std::max(0, rows_ - 1));
                snake_.clear();
                for (int i = 0; i < 4; ++i) {
                    GridPos p{std::max(0, midX - i), midY};
                    snake_.push_back({p, p, 0.45f});
                }

                for (const auto& seg : snake_) {
                    if (seg.currGrid == fruit_.pos) {
                        spawnFruit();
                        break;
                    }
                }

                std::cout << "[Event] Saved by health multiplier (" << (collisionReason ? collisionReason : "collision")
                << ") | Remaining Health Mult: x" << healthMultiplier_ << "\n";
                return;
            }

            gameOver_ = true;
            emitFeedback(SoundCue::GameOver, collisionReason);
            return;
        }

        std::vector<GridPos> oldCurr(snake_.size());
        for (std::size_t i = 0; i < snake_.size(); ++i) {
            oldCurr[i] = snake_[i].currGrid;
            snake_[i].prevGrid = snake_[i].currGrid;
        }

        snake_[0].currGrid = nextHead;
        for (std::size_t i = 1; i < snake_.size(); ++i) {
            snake_[i].currGrid = oldCurr[i - 1];
        }

        if (willEat) {
            spawnFruitBurst(fruit_.pos, fruit_.type);
            applyFruitEffect(fruit_.type);
            spawnFruit();
        }
}

void SnakeGame::spawnFruit() {
    std::vector<GridPos> freeCells;
    freeCells.reserve(static_cast<std::size_t>(cols_ * rows_));

    for (int y = 0; y < rows_; ++y) {
        for (int x = 0; x < cols_; ++x) {
            GridPos cand{x, y};
            bool occupied = false;
            for (const auto& seg : snake_) {
                if (seg.currGrid == cand || seg.prevGrid == cand) {
                    occupied = true;
                    break;
                }
            }
            if (!occupied) freeCells.push_back(cand);
        }
    }

    if (freeCells.empty()) return;

    static std::discrete_distribution<std::size_t> fruitDist({
        22.0, // FruitType::Apple
        6.0, // FruitType::Grape
        7.0, // FruitType::Banana
        5.0, // FruitType::Cherry
        12.0, // FruitType::Orange
        14.0, // FruitType::Strawberry
        3.0, // FruitType::Watermelon
        13.0, // FruitType::Lemon
        18.0, // FruitType::Blueberry
        2.0  // FruitType::Pineapple
    });

    std::uniform_int_distribution<std::size_t> cellDist(0, freeCells.size() - 1);

    fruit_.pos = freeCells[cellDist(rng_)];
    fruit_.type = static_cast<FruitType>(fruitDist(rng_));
    fruit_.spawnAnim = 0.0f;
}

void SnakeGame::renderHead(BatchRenderer2D& r, Vec2 center, float baseRadius, Vec2 targetDir, Color baseCol) const {
    float targetYaw = std::atan2(targetDir.y, targetDir.x);
    if (!headYawInitialized_) {
        headYaw_ = targetYaw;
        headYawInitialized_ = true;
    } else {
        float diff = normalizeAngle(targetYaw - headYaw_);
        headYaw_ = normalizeAngle(headYaw_ + diff * 0.32f);
    }

    Vec2 fwd{std::cos(headYaw_), std::sin(headYaw_)};
    Vec2 perp{-fwd.y, fwd.x};

    float flick = std::sin(totalTime_ * 14.0f);
    if (flick > 0.10f) {
        float ext = baseRadius * (0.42f + 0.36f * flick);
        Vec2 mouthBase{
            center.x + fwd.x * baseRadius * 0.92f,
            center.y + fwd.y * baseRadius * 0.92f
        };
        Vec2 forkBase{
            mouthBase.x + fwd.x * ext * 0.68f,
            mouthBase.y + fwd.y * ext * 0.68f
        };
        Vec2 tip{
            mouthBase.x + fwd.x * ext,
            mouthBase.y + fwd.y * ext
        };
        float forkSpread = baseRadius * 0.16f;
        Vec2 leftTip{
            tip.x + fwd.x * ext * 0.24f + perp.x * forkSpread,
            tip.y + fwd.y * ext * 0.24f + perp.y * forkSpread
        };
        Vec2 rightTip{
            tip.x + fwd.x * ext * 0.24f - perp.x * forkSpread,
            tip.y + fwd.y * ext * 0.24f - perp.y * forkSpread
        };

        Color tongueCol{0.94f, 0.20f, 0.32f, 1.0f};
        float stemW = std::max(1.0f, 1.4f * uiScale_);
        float tineW = std::max(0.75f, 0.95f * uiScale_);
        addThickSegment(r, mouthBase, forkBase, stemW, stemW * 0.85f, tongueCol);
        addThickSegment(r, forkBase, leftTip, tineW, tineW * 0.6f, tongueCol);
        addThickSegment(r, forkBase, rightTip, tineW, tineW * 0.6f, tongueCol);
    }

    Vec2 neckPt{center.x - fwd.x * baseRadius * 0.42f, center.y - fwd.y * baseRadius * 0.42f};
    Vec2 cheekPt{center.x - fwd.x * baseRadius * 0.04f, center.y - fwd.y * baseRadius * 0.04f};
    Vec2 snoutPt{center.x + fwd.x * baseRadius * 0.44f, center.y + fwd.y * baseRadius * 0.44f};

    float neckHalfW = baseRadius * 0.84f;
    float cheekHalfW = baseRadius * 1.14f;
    float snoutHalfW = baseRadius * 0.72f;

    addThickSegment(r, neckPt, cheekPt, neckHalfW, cheekHalfW, baseCol);
    addThickSegment(r, cheekPt, snoutPt, cheekHalfW, snoutHalfW, baseCol);
    r.addCircle(cheekPt, cheekHalfW, baseCol, 22, 1.16f, 0.96f, headYaw_);
    r.addCircle(snoutPt, snoutHalfW, baseCol, 18, 1.05f, 0.95f, headYaw_);

    Color crownCol{
        std::min(1.0f, baseCol.r * 0.80f),
        std::min(1.0f, baseCol.g * 0.86f),
        std::min(1.0f, baseCol.b * 0.82f + 0.03f),
        1.0f
    };
    r.addCircle({center.x - fwd.x * baseRadius * 0.08f, center.y - fwd.y * baseRadius * 0.08f},
                baseRadius * 0.48f, crownCol, 14, 1.25f, 0.75f, headYaw_);

    float eyeFwd = baseRadius * 0.14f;
    float eyeSide = baseRadius * 0.76f;
    float eyeR = baseRadius * ((bananaBoostTimer_ > 0.0f) ? 0.25f : 0.22f);

    Vec2 targetRel{
        static_cast<float>(fruit_.pos.x - snake_.front().currGrid.x),
        static_cast<float>(fruit_.pos.y - snake_.front().currGrid.y)
    };
    float targetDist = std::hypot(targetRel.x, targetRel.y);
    Vec2 lookDir = (targetDist > 1e-4f)
        ? Vec2{targetRel.x / targetDist, targetRel.y / targetDist}
        : fwd;

    for (float sign : {-1.0f, 1.0f}) {
        Vec2 eyePos{
            center.x + fwd.x * eyeFwd + perp.x * eyeSide * sign,
            center.y + fwd.y * eyeFwd + perp.y * eyeSide * sign
        };
        Vec2 browPos{
            eyePos.x - fwd.x * eyeR * 0.18f + perp.x * eyeR * 0.28f * sign,
            eyePos.y - fwd.y * eyeR * 0.18f + perp.y * eyeR * 0.28f * sign
        };
        r.addCircle(browPos, eyeR * 1.12f, crownCol, 12);
        r.addCircle(eyePos, eyeR, {1.0f, 1.0f, 1.0f, 1.0f}, 14);

        Vec2 pupilPos{
            eyePos.x + lookDir.x * eyeR * 0.34f,
            eyePos.y + lookDir.y * eyeR * 0.34f
        };
        r.addCircle(pupilPos, eyeR * 0.56f, {0.06f, 0.08f, 0.10f, 1.0f}, 12);
    }

    float nostrilFwd = baseRadius * 0.68f;
    float nostrilSide = baseRadius * 0.26f;
    float nostrilR = std::max(1.1f, baseRadius * 0.085f);
    Color nostrilCol{0.08f, 0.22f, 0.12f, 1.0f};
    for (float sign : {-1.0f, 1.0f}) {
        Vec2 nPos{
            center.x + fwd.x * nostrilFwd + perp.x * nostrilSide * sign,
            center.y + fwd.y * nostrilFwd + perp.y * nostrilSide * sign
        };
        r.addCircle(nPos, nostrilR, nostrilCol, 8);
    }
}

/* void SnakeGame::renderBanana(BatchRenderer2D& r, Vec2 center, float radius, float scale) const {
    constexpr int kSteps = 16;
    const float sway = std::sin(totalTime_ * 4.5f) * 0.20f;
    const float cosS = std::cos(sway);
    const float sinS = std::sin(sway);

    auto crescentPt = [&](float t) -> Vec2 {
        float u = (t - 0.5f) * 2.0f;
        float lx = u * radius * 0.98f;
        float ly = (u * u - 0.35f) * radius * 0.64f;
        return {
            center.x + lx * cosS - ly * sinS,
            center.y + lx * sinS + ly * cosS
        };
    };

    auto halfWidthAt = [&](float t) -> float {
        float bell = std::sin(t * kPi);
        return radius * (0.09f + 0.31f * std::pow(bell, 0.65f)) * scale;
    };

    const Color shadeCol{0.82f, 0.62f, 0.06f, 1.0f};
    const Color bodyCol{0.99f, 0.85f, 0.14f, 1.0f};
    const Color highlightCol{1.0f, 0.96f, 0.62f, 0.90f};
    const Color stemCol{0.44f, 0.30f, 0.10f, 1.0f};
    const Color tipCol{0.24f, 0.15f, 0.05f, 1.0f};

    for (int i = 0; i < kSteps; ++i) {
        float t0 = static_cast<float>(i) / static_cast<float>(kSteps);
        float t1 = static_cast<float>(i + 1) / static_cast<float>(kSteps);
        Vec2 p0 = crescentPt(t0);
        Vec2 p1 = crescentPt(t1);
        float w0 = halfWidthAt(t0);
        float w1 = halfWidthAt(t1);

        Vec2 s0{p0.x + sinS * w0 * 0.24f, p0.y + cosS * w0 * 0.24f};
        Vec2 s1{p1.x + sinS * w1 * 0.24f, p1.y + cosS * w1 * 0.24f};
        addThickSegment(r, s0, s1, w0 * 0.95f, w1 * 0.95f, shadeCol);
        addThickSegment(r, p0, p1, w0, w1, bodyCol);

        if (i >= 2 && i <= kSteps - 3) {
            Vec2 h0{p0.x - sinS * w0 * 0.28f, p0.y - cosS * w0 * 0.28f};
            Vec2 h1{p1.x - sinS * w1 * 0.28f, p1.y - cosS * w1 * 0.28f};
            addThickSegment(r, h0, h1, w0 * 0.36f, w1 * 0.36f, highlightCol);
        }
    }

    Vec2 stemStart = crescentPt(0.0f);
    Vec2 stemDir{
        -0.75f * cosS - 0.66f * sinS,
        -0.75f * sinS + 0.66f * cosS
    };
    Vec2 stemEnd{
        stemStart.x + stemDir.x * radius * 0.28f * scale,
        stemStart.y + stemDir.y * radius * 0.28f * scale
    };
    addThickSegment(r, stemStart, stemEnd, radius * 0.11f * scale, radius * 0.08f * scale, stemCol);

    Vec2 tipPos = crescentPt(1.0f);
    r.addCircle(tipPos, radius * 0.10f * scale, tipCol, 10);
} */

void SnakeGame::renderFruit(BatchRenderer2D& r, const Fruit& f) const {
    float bounce = 1.0f + 0.12f * std::sin(totalTime_ * 5.0f);
    float scale = f.spawnAnim * bounce;
    Vec2 c = cellCenter(f.pos);
    float rad = cell_ * 0.46f * scale;

    Color glowCol{1.0f, 1.0f, 1.0f, 0.12f};
    switch (f.type) {
        case FruitType::Apple:      glowCol = {0.98f, 0.28f, 0.30f, 0.16f}; break;
        case FruitType::Grape:      glowCol = {0.74f, 0.38f, 0.98f, 0.16f}; break;
        case FruitType::Banana:     glowCol = {1.00f, 0.88f, 0.26f, 0.16f}; break;
        case FruitType::Cherry:     glowCol = {0.98f, 0.24f, 0.38f, 0.16f}; break;
        case FruitType::Orange:     glowCol = {1.00f, 0.62f, 0.18f, 0.16f}; break;
        case FruitType::Strawberry: glowCol = {0.98f, 0.24f, 0.36f, 0.16f}; break;
        case FruitType::Watermelon: glowCol = {0.30f, 0.84f, 0.42f, 0.16f}; break;
        case FruitType::Lemon:      glowCol = {0.98f, 0.92f, 0.26f, 0.16f}; break;
        case FruitType::Blueberry:  glowCol = {0.34f, 0.56f, 1.00f, 0.16f}; break;
        case FruitType::Pineapple:  glowCol = {1.00f, 0.80f, 0.20f, 0.16f}; break;
    }

    const float glowPulse = 0.85f + 0.15f * std::sin(totalTime_ * 4.2f);
    const float outerGlowR = rad * (1.42f + 0.08f * std::sin(totalTime_ * 4.2f));
    const float innerGlowR = rad * 1.20f;
    r.addCircle(c, outerGlowR,
                {glowCol.r, glowCol.g, glowCol.b, glowCol.a * 0.55f * glowPulse * f.spawnAnim}, 24);
    r.addCircle(c, innerGlowR,
                {glowCol.r, glowCol.g, glowCol.b, glowCol.a * glowPulse * f.spawnAnim}, 24);

    switch (f.type) {
        case FruitType::Apple: {
            r.addCircle({c.x + rad * 0.10f, c.y + rad * 0.12f}, rad * 0.96f,
                        {0.68f, 0.10f, 0.14f, 1.0f}, 22, 1.06f, 0.95f);
            r.addCircle(c, rad, {0.93f, 0.19f, 0.21f, 1.0f}, 22, 1.06f, 0.95f);
            r.addCircle({c.x - rad * 0.34f, c.y - rad * 0.28f}, rad * 0.26f,
                        {1.0f, 0.72f, 0.72f, 0.70f}, 12);
            r.addCircle({c.x - rad * 0.48f, c.y - rad * 0.42f}, rad * 0.10f,
                        {1.0f, 0.95f, 0.95f, 0.80f}, 8);

            Vec2 stemBase{c.x, c.y - rad * 0.82f};
            Vec2 stemTip{c.x + rad * 0.12f, c.y - rad * 1.32f};
            addThickSegment(r, stemBase, stemTip,
                            std::max(1.4f, rad * 0.08f),
                            std::max(1.0f, rad * 0.06f),
                            {0.44f, 0.25f, 0.10f, 1.0f});

            r.addCircle({c.x + rad * 0.42f, c.y - rad * 1.08f}, rad * 0.34f,
                        {0.18f, 0.72f, 0.26f, 1.0f}, 14, 1.45f, 0.62f, -0.35f);
            r.addCircle({c.x + rad * 0.46f, c.y - rad * 1.14f}, rad * 0.16f,
                        {0.34f, 0.88f, 0.36f, 0.65f}, 10, 1.35f, 0.55f, -0.35f);
            break;
        }
        case FruitType::Grape: {
            float g = rad * 0.35f;
            const Color darkBerry{0.42f, 0.15f, 0.64f, 1.0f};
            const Color berryCol{0.64f, 0.25f, 0.88f, 1.0f};
            const Color glossCol{0.90f, 0.66f, 1.0f, 0.68f};

            const Vec2 backBerries[2]{
                {c.x - g * 0.42f, c.y + g * 0.10f},
                {c.x + g * 0.42f, c.y + g * 0.10f}
            };
            for (const auto& bp : backBerries) {
                r.addCircle(bp, g * 0.96f, darkBerry, 14);
            }

            const Vec2 frontBerries[6]{
                {c.x - g * 0.95f, c.y - g * 0.62f},
                {c.x + g * 0.95f, c.y - g * 0.62f},
                {c.x,               c.y - g * 1.18f},
                {c.x - g * 0.82f, c.y + g * 0.52f},
                {c.x + g * 0.82f, c.y + g * 0.52f},
                {c.x,               c.y + g * 1.48f}
            };
            for (const auto& bp : frontBerries) {
                float br = (bp.y > c.y + g) ? g * 0.90f : g;
                r.addCircle(bp, br, berryCol, 16);
                r.addCircle({bp.x - br * 0.30f, bp.y - br * 0.30f}, br * 0.28f, glossCol, 10);
            }

            Vec2 stemStart{c.x, c.y - g * 1.15f};
            Vec2 stemEnd{c.x + g * 0.25f, c.y - g * 1.85f};
            addThickSegment(r, stemStart, stemEnd,
                            std::max(1.2f, g * 0.22f),
                            std::max(0.9f, g * 0.16f),
                            {0.44f, 0.28f, 0.11f, 1.0f});
            r.addCircle({c.x + g * 0.88f, c.y - g * 1.72f}, g * 0.68f,
                        {0.24f, 0.82f, 0.32f, 1.0f}, 12, 1.38f, 0.65f, -0.30f);
            break;
        }
        case FruitType::Banana: {
            //renderBanana(r, c, cell_ * 0.46f, scale);
            //BatchRenderer2D& r;
            Vec2 center = c; 
            float radius = cell_ * 0.46f;
            //float scale
            constexpr int kSteps = 16;
            const float sway = std::sin(totalTime_ * 4.5f) * 0.20f;
            const float cosS = std::cos(sway);
            const float sinS = std::sin(sway);

            auto crescentPt = [&](float t) -> Vec2 {
                float u = (t - 0.5f) * 2.0f;
                float lx = u * radius * 0.98f;
                float ly = (u * u - 0.35f) * radius * 0.64f;
                return {
                    center.x + lx * cosS - ly * sinS,
                    center.y + lx * sinS + ly * cosS
                };
            };

            auto halfWidthAt = [&](float t) -> float {
                float bell = std::sin(t * kPi);
                return radius * (0.09f + 0.31f * std::pow(bell, 0.65f)) * scale;
            };

            const Color shadeCol{0.82f, 0.62f, 0.06f, 1.0f};
            const Color bodyCol{0.99f, 0.85f, 0.14f, 1.0f};
            const Color highlightCol{1.0f, 0.96f, 0.62f, 0.90f};
            const Color stemCol{0.44f, 0.30f, 0.10f, 1.0f};
            const Color tipCol{0.24f, 0.15f, 0.05f, 1.0f};

            for (int i = 0; i < kSteps; ++i) {
                float t0 = static_cast<float>(i) / static_cast<float>(kSteps);
                float t1 = static_cast<float>(i + 1) / static_cast<float>(kSteps);
                Vec2 p0 = crescentPt(t0);
                Vec2 p1 = crescentPt(t1);
                float w0 = halfWidthAt(t0);
                float w1 = halfWidthAt(t1);

                Vec2 s0{p0.x + sinS * w0 * 0.24f, p0.y + cosS * w0 * 0.24f};
                Vec2 s1{p1.x + sinS * w1 * 0.24f, p1.y + cosS * w1 * 0.24f};
                addThickSegment(r, s0, s1, w0 * 0.95f, w1 * 0.95f, shadeCol);
                addThickSegment(r, p0, p1, w0, w1, bodyCol);

                if (i >= 2 && i <= kSteps - 3) {
                    Vec2 h0{p0.x - sinS * w0 * 0.28f, p0.y - cosS * w0 * 0.28f};
                    Vec2 h1{p1.x - sinS * w1 * 0.28f, p1.y - cosS * w1 * 0.28f};
                    addThickSegment(r, h0, h1, w0 * 0.36f, w1 * 0.36f, highlightCol);
                }
            }

            Vec2 stemStart = crescentPt(0.0f);
            Vec2 stemDir{
                -0.75f * cosS - 0.66f * sinS,
                -0.75f * sinS + 0.66f * cosS
            };
            Vec2 stemEnd{
                stemStart.x + stemDir.x * radius * 0.28f * scale,
                stemStart.y + stemDir.y * radius * 0.28f * scale
            };
            addThickSegment(r, stemStart, stemEnd, radius * 0.11f * scale, radius * 0.08f * scale, stemCol);

            Vec2 tipPos = crescentPt(1.0f);
            r.addCircle(tipPos, radius * 0.10f * scale, tipCol, 10);
            break;
        }
        case FruitType::Cherry: {
            float cr = rad * 0.46f;
            Vec2 leftC{c.x - rad * 0.46f, c.y + rad * 0.34f};
            Vec2 rightC{c.x + rad * 0.46f, c.y + rad * 0.24f};
            Vec2 crownPt{c.x + rad * 0.04f, c.y - rad * 1.05f};

            r.addCircle({leftC.x + cr * 0.12f, leftC.y + cr * 0.14f}, cr * 0.96f,
                        {0.62f, 0.06f, 0.14f, 1.0f}, 18);
            r.addCircle(leftC, cr, {0.92f, 0.11f, 0.24f, 1.0f}, 18);
            r.addCircle({leftC.x - cr * 0.32f, leftC.y - cr * 0.30f}, cr * 0.28f,
                        {1.0f, 0.68f, 0.74f, 0.72f}, 10);

            r.addCircle({rightC.x + cr * 0.12f, rightC.y + cr * 0.14f}, cr * 0.96f,
                        {0.62f, 0.06f, 0.14f, 1.0f}, 18);
            r.addCircle(rightC, cr, {0.92f, 0.11f, 0.24f, 1.0f}, 18);
            r.addCircle({rightC.x - cr * 0.32f, rightC.y - cr * 0.30f}, cr * 0.28f,
                        {1.0f, 0.68f, 0.74f, 0.72f}, 10);

            float stemHalf = std::max(1.2f, rad * 0.055f);
            addThickSegment(r, {leftC.x, leftC.y - cr * 0.75f}, crownPt,
                            stemHalf, stemHalf * 0.8f, {0.22f, 0.68f, 0.24f, 1.0f});
            addThickSegment(r, {rightC.x, rightC.y - cr * 0.75f}, crownPt,
                            stemHalf, stemHalf * 0.8f, {0.22f, 0.68f, 0.24f, 1.0f});
            r.addCircle({crownPt.x + rad * 0.34f, crownPt.y - rad * 0.06f}, rad * 0.26f,
                        {0.26f, 0.80f, 0.30f, 1.0f}, 12, 1.4f, 0.62f, -0.25f);
            break;
        }
        case FruitType::Orange: {
            r.addCircle({c.x + rad * 0.10f, c.y + rad * 0.12f}, rad * 0.95f,
                        {0.78f, 0.34f, 0.04f, 1.0f}, 22);
            r.addCircle(c, rad * 0.96f, {0.99f, 0.54f, 0.08f, 1.0f}, 22);
            r.addCircle({c.x - rad * 0.30f, c.y - rad * 0.28f}, rad * 0.28f,
                        {1.0f, 0.82f, 0.40f, 0.65f}, 12);

            const Color poreCol{0.86f, 0.42f, 0.05f, 0.55f};
            r.addCircle({c.x + rad * 0.24f, c.y + rad * 0.18f}, rad * 0.06f, poreCol, 8);
            r.addCircle({c.x - rad * 0.18f, c.y + rad * 0.32f}, rad * 0.055f, poreCol, 8);
            r.addCircle({c.x + rad * 0.34f, c.y - rad * 0.16f}, rad * 0.055f, poreCol, 8);

            r.addCircle({c.x, c.y - rad * 0.88f}, rad * 0.11f,
                        {0.42f, 0.26f, 0.10f, 1.0f}, 10);
            r.addCircle({c.x + rad * 0.36f, c.y - rad * 1.02f}, rad * 0.30f,
                        {0.20f, 0.78f, 0.28f, 1.0f}, 14, 1.4f, 0.62f, -0.35f);
            break;
        }
        case FruitType::Strawberry: {
            Vec2 topC{c.x, c.y - rad * 0.30f};
            Vec2 midC{c.x, c.y + rad * 0.08f};
            Vec2 tipC{c.x, c.y + rad * 0.62f};
            r.addCircle(topC, rad * 0.72f, {0.94f, 0.16f, 0.26f, 1.0f}, 18, 1.15f, 0.90f);
            r.addCircle(midC, rad * 0.64f, {0.88f, 0.12f, 0.22f, 1.0f}, 18, 1.10f, 0.95f);
            r.addCircle(tipC, rad * 0.36f, {0.82f, 0.10f, 0.20f, 1.0f}, 14, 0.95f, 1.15f);

            const Color seedCol{1.0f, 0.90f, 0.45f, 0.90f};
            const float seedR = std::max(0.9f, rad * 0.055f);
            r.addCircle({c.x - rad * 0.28f, c.y - rad * 0.06f}, seedR, seedCol, 8);
            r.addCircle({c.x + rad * 0.28f, c.y - rad * 0.06f}, seedR, seedCol, 8);
            r.addCircle({c.x,               c.y + rad * 0.04f}, seedR, seedCol, 8);
            r.addCircle({c.x - rad * 0.20f, c.y + rad * 0.32f}, seedR, seedCol, 8);
            r.addCircle({c.x + rad * 0.20f, c.y + rad * 0.32f}, seedR, seedCol, 8);

            const Color capCol{0.20f, 0.76f, 0.30f, 1.0f};
            r.addCircle({c.x,               c.y - rad * 0.76f}, rad * 0.24f, capCol, 10, 1.25f, 0.70f);
            r.addCircle({c.x - rad * 0.36f, c.y - rad * 0.68f}, rad * 0.22f, capCol, 10, 1.35f, 0.65f, -0.45f);
            r.addCircle({c.x + rad * 0.36f, c.y - rad * 0.68f}, rad * 0.22f, capCol, 10, 1.35f, 0.65f, 0.45f);
            break;
        }
        case FruitType::Watermelon: {
            r.addCircle({c.x + rad * 0.08f, c.y + rad * 0.10f}, rad * 0.96f,
                        {0.10f, 0.42f, 0.16f, 1.0f}, 22);
            r.addCircle(c, rad * 0.96f, {0.20f, 0.68f, 0.26f, 1.0f}, 22);

            const Color stripeCol{0.11f, 0.44f, 0.16f, 0.85f};
            for (float dx : {-0.48f, 0.0f, 0.48f}) {
                addThickSegment(r,
                                {c.x + rad * dx * 0.65f, c.y - rad * 0.72f},
                                {c.x + rad * dx, c.y + rad * 0.72f},
                                rad * 0.09f, rad * 0.09f, stripeCol);
            }

            r.addCircle(c, rad * 0.70f, {0.93f, 0.22f, 0.30f, 1.0f}, 20);
            r.addCircle({c.x - rad * 0.22f, c.y - rad * 0.22f}, rad * 0.18f,
                        {1.0f, 0.70f, 0.74f, 0.55f}, 10);

            const Color seedCol{0.10f, 0.10f, 0.12f, 0.90f};
            const float sr = std::max(1.0f, rad * 0.065f);
            r.addCircle({c.x - rad * 0.24f, c.y - rad * 0.06f}, sr, seedCol, 8);
            r.addCircle({c.x + rad * 0.24f, c.y - rad * 0.06f}, sr, seedCol, 8);
            r.addCircle({c.x,               c.y + rad * 0.22f}, sr, seedCol, 8);
            break;
        }
        case FruitType::Lemon: {
            r.addCircle({c.x + rad * 0.08f, c.y + rad * 0.10f}, rad * 0.82f,
                        {0.76f, 0.66f, 0.06f, 1.0f}, 20, 1.24f, 0.86f, -0.35f);
            r.addCircle(c, rad * 0.84f, {0.99f, 0.90f, 0.18f, 1.0f}, 20, 1.24f, 0.86f, -0.35f);
            r.addCircle({c.x - rad * 0.26f, c.y - rad * 0.24f}, rad * 0.22f,
                        {1.0f, 0.98f, 0.68f, 0.75f}, 10);

            r.addCircle({c.x - rad * 0.88f, c.y + rad * 0.54f}, rad * 0.15f,
                        {0.96f, 0.86f, 0.16f, 1.0f}, 10);
            r.addCircle({c.x + rad * 0.88f, c.y - rad * 0.54f}, rad * 0.15f,
                        {0.96f, 0.86f, 0.16f, 1.0f}, 10);
            r.addCircle({c.x + rad * 0.38f, c.y - rad * 0.86f}, rad * 0.26f,
                        {0.22f, 0.78f, 0.30f, 1.0f}, 12, 1.4f, 0.60f, -0.30f);
            break;
        }
        case FruitType::Blueberry: {
            r.addCircle({c.x + rad * 0.08f, c.y + rad * 0.10f}, rad * 0.86f,
                        {0.14f, 0.22f, 0.62f, 1.0f}, 20);
            r.addCircle(c, rad * 0.86f, {0.26f, 0.42f, 0.92f, 1.0f}, 20);
            r.addCircle({c.x - rad * 0.28f, c.y - rad * 0.26f}, rad * 0.24f,
                        {0.68f, 0.82f, 1.0f, 0.70f}, 12);

            const Color crownCol{0.14f, 0.20f, 0.52f, 0.85f};
            r.addCircle({c.x,               c.y - rad * 0.56f}, rad * 0.16f, crownCol, 8, 1.3f, 0.65f);
            r.addCircle({c.x - rad * 0.16f, c.y - rad * 0.50f}, rad * 0.10f, crownCol, 8);
            r.addCircle({c.x + rad * 0.16f, c.y - rad * 0.50f}, rad * 0.10f, crownCol, 8);
            break;
        }
        case FruitType::Pineapple: {
            const Color crownCol{0.20f, 0.76f, 0.30f, 1.0f};
            r.addCircle({c.x,               c.y - rad * 0.96f}, rad * 0.26f, crownCol, 10, 0.75f, 1.35f);
            r.addCircle({c.x - rad * 0.30f, c.y - rad * 0.84f}, rad * 0.24f, crownCol, 10, 0.80f, 1.30f, -0.45f);
            r.addCircle({c.x + rad * 0.30f, c.y - rad * 0.84f}, rad * 0.24f, crownCol, 10, 0.80f, 1.30f, 0.45f);

            r.addCircle({c.x + rad * 0.08f, c.y + rad * 0.16f}, rad * 0.78f,
                        {0.78f, 0.52f, 0.08f, 1.0f}, 20, 0.88f, 1.15f);
            r.addCircle({c.x, c.y + rad * 0.12f}, rad * 0.78f,
                        {0.98f, 0.76f, 0.14f, 1.0f}, 20, 0.88f, 1.15f);

            const Color diamondCol{0.76f, 0.48f, 0.06f, 0.75f};
            for (float dy : {-0.24f, 0.12f, 0.48f}) {
                for (float dx : {-0.26f, 0.0f, 0.26f}) {
                    r.addCircle({c.x + rad * dx, c.y + rad * dy}, rad * 0.11f, diamondCol, 8, 1.15f, 0.85f);
                }
            }
            break;
        }
    }
}

void SnakeGame::renderHud(BatchRenderer2D& r, float boardW, float boardH) const {
    const float hudScale = 2.4f * uiScale_;
    const float smallScale = 1.9f * uiScale_;
    const float topY = std::max(8.0f, offsetY_ - (28.0f * uiScale_));

    const std::string scoreLabel = "SCORE: " + std::to_string(score_);
    r.addText(scoreLabel, offsetX_, topY, hudScale, {0.92f, 0.96f, 0.94f, 1.0f});

    const std::string highLabel = "HIGH: " + std::to_string(highScore_);
    const float scoreW = r.measureTextWidth(scoreLabel, hudScale);
    const float highX = offsetX_ + scoreW + 24.0f * uiScale_;
    r.addText(highLabel, highX, topY, hudScale, {0.99f, 0.84f, 0.22f, 1.0f});

    const float highW = r.measureTextWidth(highLabel, hudScale);
    const std::string borderLabel = wrapMode_ ? "WRAP 1.0X" : "SOLID +25%";
    const Color borderTextCol = wrapMode_
        ? Color{0.32f, 0.78f, 0.96f, 1.0f}
        : Color{0.96f, 0.64f, 0.28f, 1.0f};
    const float borderX = highX + highW + 22.0f * uiScale_;
    r.addText(borderLabel, borderX, topY, smallScale, borderTextCol);

    const float borderW = r.measureTextWidth(borderLabel, smallScale);
    const float heartSize = 18.0f * uiScale_;
    const float heartCx = borderX + borderW + 22.0f * uiScale_ + heartSize * 0.5f;
    const float heartCy = topY + 7.5f * uiScale_;
    drawHealthHeart(r, heartCx, heartCy, heartSize, {0.95f, 0.24f, 0.34f, 1.0f});

    const std::string multLabel = "X" + std::to_string(healthMultiplier_);
    r.addText(multLabel, heartCx + heartSize * 0.65f + 4.0f * uiScale_, topY, smallScale,
              {0.98f, 0.42f, 0.48f, 1.0f});

    float rightCursor = offsetX_ + boardW;
    const float meterW = 92.0f * uiScale_;
    const float meterH = std::max(6.0f, 9.0f * uiScale_);

    if (bananaBoostTimer_ > 0.0f) {
        std::string label = "BOOST " + formatSeconds1(bananaBoostTimer_);
        float textW = r.measureTextWidth(label, smallScale);
        float x = rightCursor - std::max(meterW, textW);
        r.addText(label, x, topY - 5.0f * uiScale_, smallScale, {0.99f, 0.84f, 0.12f, 1.0f});
        drawEffectMeter(r, x, topY + 11.0f * uiScale_, meterW, meterH,
                        bananaBoostTimer_ / kBananaBoostDuration,
                        {0.99f, 0.84f, 0.12f, 1.0f});
        rightCursor = x - 14.0f * uiScale_;
    }

    if (orangeSlowTimer_ > 0.0f) {
        std::string label = "SLOW " + formatSeconds1(orangeSlowTimer_);
        float textW = r.measureTextWidth(label, smallScale);
        float x = rightCursor - std::max(meterW, textW);
        r.addText(label, x, topY - 5.0f * uiScale_, smallScale, {0.22f, 0.78f, 0.96f, 1.0f});
        drawEffectMeter(r, x, topY + 11.0f * uiScale_, meterW, meterH,
                        orangeSlowTimer_ / kOrangeSlowDuration,
                        {0.22f, 0.78f, 0.96f, 1.0f});
        rightCursor = x - 14.0f * uiScale_;
    }

    if (grapeDoubleScoreTimer_ > 0.0f) {
        std::string label = "2X " + formatSeconds1(grapeDoubleScoreTimer_);
        float textW = r.measureTextWidth(label, smallScale);
        float x = rightCursor - std::max(meterW, textW);
        r.addText(label, x, topY - 5.0f * uiScale_, smallScale, {0.72f, 0.36f, 0.96f, 1.0f});
        drawEffectMeter(r, x, topY + 11.0f * uiScale_, meterW, meterH,
                        grapeDoubleScoreTimer_ / kGrapeDoubleScoreDuration,
                        {0.68f, 0.30f, 0.92f, 1.0f});
    }

    const float bottomY = offsetY_ + boardH + 10.0f * uiScale_;
    r.addText("WASD/ARROWS: MOVE  P: PAUSE  B: BORDER  F/F11: FULLSCREEN  SHIFT+H: RESET HIGH",
              offsetX_, bottomY, std::max(1.45f, 1.75f * uiScale_),
              {0.55f, 0.62f, 0.68f, 1.0f});
}

void SnakeGame::renderPauseOverlay(BatchRenderer2D& r, float boardW, float boardH) const {
    r.addRect(offsetX_, offsetY_, boardW, boardH, {0.03f, 0.04f, 0.06f, 0.50f});

    const float boxW = std::min(boardW * 0.62f, 640.0f * uiScale_);
    const float boxH = std::max(110.0f * uiScale_, boardH * 0.24f);
    const float boxX = offsetX_ + (boardW - boxW) * 0.5f;
    const float boxY = offsetY_ + (boardH - boxH) * 0.5f;

    r.addRect(boxX, boxY, boxW, boxH, {0.08f, 0.10f, 0.14f, 0.95f});
    r.addRect(boxX, boxY, boxW, std::max(3.0f, 4.0f * uiScale_), {0.32f, 0.78f, 0.96f, 1.0f});

    constexpr std::string_view title = "PAUSED";
    constexpr std::string_view subtitle = "PRESS P TO RESUME";

    const float titleScale = 4.0f * uiScale_;
    const float titleW = r.measureTextWidth(title, titleScale);
    r.addText(title, boxX + (boxW - titleW) * 0.5f, boxY + 20.0f * uiScale_, titleScale,
              {0.94f, 0.97f, 1.0f, 1.0f});

    const float subScale = 2.2f * uiScale_;
    const float subW = r.measureTextWidth(subtitle, subScale);
    r.addText(subtitle, boxX + (boxW - subW) * 0.5f, boxY + boxH - 34.0f * uiScale_, subScale,
              {0.62f, 0.78f, 0.90f, 1.0f});
}

void SnakeGame::renderGameOverOverlay(BatchRenderer2D& r, float boardW, float boardH) const {
    r.addRect(offsetX_, offsetY_, boardW, boardH, {0.03f, 0.04f, 0.06f, 0.55f});

    const float boxW = std::min(boardW * 0.74f, 760.0f * uiScale_);
    const float boxH = std::max(150.0f * uiScale_, boardH * 0.34f);
    const float boxX = offsetX_ + (boardW - boxW) * 0.5f;
    const float boxY = offsetY_ + (boardH - boxH) * 0.5f;

    r.addRect(boxX, boxY, boxW, boxH, {0.07f, 0.08f, 0.11f, 0.95f});
    r.addRect(boxX, boxY, boxW, std::max(3.0f, 4.0f * uiScale_), {0.95f, 0.32f, 0.28f, 1.0f});

    constexpr std::string_view title = "GAME OVER";
    const float titleScale = 3.8f * uiScale_;
    const float titleW = r.measureTextWidth(title, titleScale);
    r.addText(title, boxX + (boxW - titleW) * 0.5f, boxY + 18.0f * uiScale_, titleScale,
              {0.98f, 0.38f, 0.34f, 1.0f});

    const std::string finalScore = "SCORE: " + std::to_string(score_) +
                                   "   HIGH: " + std::to_string(highScore_);
    const float scoreScale = 2.5f * uiScale_;
    const float scoreW = r.measureTextWidth(finalScore, scoreScale);
    r.addText(finalScore, boxX + (boxW - scoreW) * 0.5f, boxY + 58.0f * uiScale_, scoreScale,
              {0.94f, 0.96f, 0.95f, 1.0f});

    if (score_ > 0 && score_ == highScore_) {
        constexpr std::string_view newBest = "NEW HIGH SCORE!";
        const float bestScale = 2.0f * uiScale_;
        const float bestW = r.measureTextWidth(newBest, bestScale);
        r.addText(newBest, boxX + (boxW - bestW) * 0.5f, boxY + 86.0f * uiScale_, bestScale,
                  {0.99f, 0.84f, 0.22f, 1.0f});
    }

    constexpr std::string_view restartHint = "PRESS R, ENTER, OR SPACE TO RESTART";
    const float hintScale = 2.0f * uiScale_;
    const float hintW = r.measureTextWidth(restartHint, hintScale);
    r.addText(restartHint, boxX + (boxW - hintW) * 0.5f, boxY + boxH - 28.0f * uiScale_, hintScale,
              {0.72f, 0.78f, 0.84f, 1.0f});
}
