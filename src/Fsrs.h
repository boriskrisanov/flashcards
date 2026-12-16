#pragma once

#include <QList>
#include <QString>
#include <QtGlobal>

#include <array>
#include <optional>

class QRandomGenerator;

// FSRS-6 spaced-repetition scheduler.
//
// A port of the reference implementation, py-fsrs 6.x
// (https://github.com/open-spaced-repetition/py-fsrs), which uses the same
// maths as Anki. Pure computation: no database or UI. All timestamps are UTC
// milliseconds since the Unix epoch, like the database.
namespace Fsrs
{

// Values match the `state` column of `cards`.
enum class State
{
    New = 0,
    Learning = 1,
    Review = 2,
    Relearning = 3
};

// Values match the `grade` column of `reviews`, and are used numerically in
// the formulas.
enum class Grade
{
    Again = 1,
    Hard = 2,
    Good = 3,
    Easy = 4
};

inline constexpr int ParameterCount = 21;
using Weights = std::array<double, ParameterCount>;

// Default FSRS-6 weights w0..w20, from py-fsrs 6.3.4.
inline constexpr Weights DefaultWeights{
    0.212,
    1.2931,
    2.3065,
    8.2956,
    6.4133,
    0.8334,
    3.0194,
    0.001,
    1.8722,
    0.1666,
    0.796,
    1.4835,
    0.0614,
    0.2629,
    1.6483,
    0.6014,
    1.8729,
    0.5425,
    0.0912,
    0.0658,
    0.1542,
};

inline constexpr double MinStability = 0.001;
inline constexpr double MinDifficulty = 1.0;
inline constexpr double MaxDifficulty = 10.0;
inline constexpr qint64 DayMs = 86'400'000;

struct Parameters
{
    Weights w = DefaultWeights;
    double desiredRetention = 0.9;                  // target probability of recall when a card is due
    int maximumInterval = 36500;                    // days
    QList<qint64> learningStepsMs{60'000, 600'000}; // 1 min, 10 min
    QList<qint64> relearningStepsMs{600'000};       // 10 min
    bool fuzz = true;                               // randomise review intervals slightly

    // Checks the weights against the bounds the reference implementation
    // accepts, and the other settings for sanity.
    bool isValid(QString *error = nullptr) const;
};

// A card's scheduling state. A card that has never been reviewed is the
// default value (state New, no stability or difficulty).
struct Memory
{
    State state = State::New;
    std::optional<int> step;          // index into the (re)learning steps while in them
    std::optional<double> stability;  // days until recall probability falls to 90 %
    std::optional<double> difficulty; // 1 (easy) to 10 (hard)
    std::optional<qint64> lastReviewMs;
    std::optional<qint64> dueMs; // nullopt until first reviewed

    bool operator==(const Memory &) const = default;
};

struct ReviewResult
{
    Memory after;
    // Probability of recall at review time, before the review. nullopt for a
    // card with no memory state yet (new).
    std::optional<double> retrievabilityBefore;
    qint64 intervalMs = 0; // time until due, after fuzz
};

class Scheduler
{
  public:
    // The parameters must be valid (Parameters::isValid).
    explicit Scheduler(Parameters parameters = {});

    const Parameters &parameters() const
    {
        return m_p;
    }

    // Applies a review with `grade` at `nowMs`. Fuzz, when enabled, draws from
    // `rng`, or QRandomGenerator::global() if null.
    ReviewResult review(const Memory &card, Grade grade, qint64 nowMs,
                        QRandomGenerator *rng = nullptr) const;

    // Probability of recall at `nowMs`; nullopt if the card has no memory state.
    std::optional<double> retrievability(const Memory &card, qint64 nowMs) const;

    // Forgetting curve: probability of recall `elapsedDays` after a review.
    double forgettingCurve(double elapsedDays, double stability) const;

    // Whole-day interval at which recall probability reaches the desired
    // retention, before fuzz.
    int intervalDays(double stability) const;

    // The formulas, exposed for testing.
    double initialStability(Grade grade) const;
    double initialDifficulty(Grade grade, bool clamp = true) const;
    double nextDifficulty(double difficulty, Grade grade) const;
    double shortTermStability(double stability, Grade grade) const;
    double nextStability(double difficulty, double stability, double retrievability,
                         Grade grade) const;
    // Range of whole days a fuzzed interval is drawn from.
    std::pair<int, int> fuzzRange(int intervalDays) const;

  private:
    double recallStability(double difficulty, double stability, double retrievability,
                           Grade grade) const;
    double forgetStability(double difficulty, double stability, double retrievability) const;
    int fuzzedIntervalDays(int intervalDays, QRandomGenerator *rng) const;

    Parameters m_p;
    double m_decay;  // -w20
    double m_factor; // 0.9^(1/decay) - 1, so that R(S, S) = 0.9
};

} // namespace Fsrs
