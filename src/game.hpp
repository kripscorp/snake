#pragma once

#include "renderer.hpp"

#include <deque>
#include <filesystem>
#include <random>
#include <string>
#include <vector>

enum class Direction { Up, Down, Left, Right };

enum class FruitType {
    Apple,
    Grape,
    Banana,
    Cherry,
    Orange,
    Strawberry,
    Watermelon,
    Lemon,
    Blueberry,
    Pineapple
};

enum class SoundCue {
    EatFruit,
    BoostStart,
    GameOver,
    PauseToggle,
    ModeToggle,
    HighScoreReset
};

struct GridPos {
    int x = 0;
    int y = 0;
    bool operator==(const GridPos& other) const { return x == other.x && y == other.y; }
};

struct SnakeSegment {
    GridPos prevGrid;
    GridPos currGrid;
    float popTimer = 0.0f;
};

struct Fruit {
    GridPos pos;
    FruitType type = FruitType::Apple;
    float spawnAnim = 0.0f;
};

struct ScorePopup {
    std::string text;
    Vec2 pos;
    float vy = -38.0f;
    float age = 0.0f;
    float duration = 0.95f;
    Color col{1.0f, 1.0f, 1.0f, 1.0f};
};

class SnakeGame {
public:
    SnakeGame(int gridCols, int gridRows, int viewportWidth, int viewportHeight);

    void reset();
    void resetHighScore();
    void setViewportSize(int width, int height);
    void togglePause();
    void toggleWrapMode();
    void queueDirection(Direction nextDir);
    void update(float dt);
    void render(BatchRenderer2D& r) const;

    bool isPaused() const { return paused_; }
    bool isGameOver() const { return gameOver_; }
    bool isWrapMode() const { return wrapMode_; }
    int score() const { return score_; }
    int highScore() const { return highScore_; }
    int healthMultiplier() const { return healthMultiplier_; }
    bool hasEatenFruitThisStep() const { return ateFruitThisStep_; }
    FruitType lastEatenFruit() const { return lastEatenFruit_; }

private:
    static bool isOpposite(Direction a, Direction b);
    static Vec2 dirVector(Direction d);
    static int baseFruitPoints(FruitType t);
    static const char* fruitName(FruitType t);
    static std::filesystem::path resolveHighScorePath();

    void recomputeLayout();
    void clampEntitiesToGrid(float prevOffsetX, float prevOffsetY, float prevBoardW, float prevBoardH);
    int applyBorderScoreModifier(int pts) const;
    int loadHighScore() const;
    void saveHighScore() const;
    void addScorePoints(int pts);
    void emitFeedback(SoundCue cue, const char* detail = nullptr) const;
    Vec2 cellCenter(GridPos pos) const;
    Vec2 interpolatedHeadPos() const;
    Vec2 sampleSpinePos(float spineParam, float alpha) const;
    void spawnFruitBurst(GridPos pos, FruitType type);
    void stepGrid();
    void applyFruitEffect(FruitType type);
    void spawnFruit();
    float currentTickInterval() const;
    void renderHead(BatchRenderer2D& r, Vec2 center, float baseRadius, Vec2 targetDir, Color baseCol) const;
    void renderFruit(BatchRenderer2D& r, const Fruit& f) const;
    void renderBanana(BatchRenderer2D& r, Vec2 center, float radius, float scale) const;
    void renderScorePopups(BatchRenderer2D& r, float boardW, float boardH) const;
    void renderHud(BatchRenderer2D& r, float boardW, float boardH) const;
    void renderPauseOverlay(BatchRenderer2D& r, float boardW, float boardH) const;
    void renderGameOverOverlay(BatchRenderer2D& r, float boardW, float boardH) const;

    int minCols_;
    int minRows_;
    int cols_;
    int rows_;
    int viewportW_ = 1280;
    int viewportH_ = 720;
    float cell_ = 32.0f;
    float offsetX_ = 32.0f;
    float offsetY_ = 56.0f;
    float uiScale_ = 1.0f;

    std::filesystem::path highScorePath_;

    std::deque<SnakeSegment> snake_;
    std::deque<Direction> dirQueue_;
    Direction currentDir_ = Direction::Right;

    Fruit fruit_;
    ParticleSystem2D particles_;
    MotionTrail2D boostTrail_;
    std::vector<ScorePopup> scorePopups_;
    mutable std::mt19937 rng_;

    static constexpr int kHealthMultiplierStepScore = 250;

    static constexpr float kBaseTickInterval = 0.14f;
    static constexpr float kBananaBoostTickInterval = 0.095f;
    static constexpr float kOrangeSlowTickInterval = 0.185f;

    static constexpr float kBananaBoostDuration = 4.5f;
    static constexpr float kOrangeSlowDuration = 5.0f;
    static constexpr float kGrapeDoubleScoreDuration = 6.0f;

    float bananaBoostTimer_ = 0.0f;
    float orangeSlowTimer_ = 0.0f;
    float grapeDoubleScoreTimer_ = 0.0f;

    float tickAccumulator_ = 0.0f;
    float totalTime_ = 0.0f;
    float slitherPhase_ = 0.0f;
    mutable float headYaw_ = 0.0f;
    mutable bool headYawInitialized_ = false;
    int score_ = 0;
    int highScore_ = 0;
    int healthMultiplier_ = 1;
    bool paused_ = false;
    bool gameOver_ = false;
    bool wrapMode_ = false;
    bool ateFruitThisStep_ = false;
    FruitType lastEatenFruit_ = FruitType::Apple;
};