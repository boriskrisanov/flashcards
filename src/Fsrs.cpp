#include "Fsrs.h"

#include <QRandomGenerator>

#include <algorithm>
#include <cmath>

namespace Fsrs
{

namespace
{

// Parameter bounds accepted by py-fsrs 6.3.4.
constexpr Weights LowerBounds{
    MinStability,
    MinStability,
    MinStability,
    MinStability,
    1.0,
    0.001,
    0.001,
    0.001,
    0.0,
    0.0,
    0.001,
    0.001,
    0.001,
    0.001,
    0.0,
    0.0,
    1.0,
    0.0,
    0.0,
    0.0,
    0.1,
};
constexpr Weights UpperBounds{
    100.0,
    100.0,
    100.0,
    100.0,
    10.0,
    4.0,
    4.0,
    0.75,
    4.5,
    0.8,
    3.5,
    5.0,
    0.25,
    0.9,
    4.0,
    1.0,
    6.0,
    2.0,
    2.0,
    0.8,
    0.8,
};

struct FuzzRange
{
    double start, end, factor;
};
constexpr FuzzRange FuzzRanges[] = {
    {2.5, 7.0, 0.15},
    {7.0, 20.0, 0.10},
    {20.0, INFINITY, 0.05},
};

double clampStability(double s)
{
    return std::max(s, MinStability);
}
double clampDifficulty(double d)
{
    return std::clamp(d, MinDifficulty, MaxDifficulty);
}

// Python's round(): nearest integer, ties to even. std::nearbyint does the
// same in the default rounding mode.
int roundHalfEven(double x)
{
    return static_cast<int>(std::nearbyint(x));
}

// Whole days between two timestamps, rounded down (like timedelta.days).
qint64 elapsedWholeDays(qint64 fromMs, qint64 toMs)
{
    const qint64 diff = toMs - fromMs;
    qint64 days = diff / DayMs;
    if (diff % DayMs != 0 && diff < 0)
        --days;
    return days;
}

int g(Grade grade)
{
    return static_cast<int>(grade);
}

} // namespace

bool Parameters::isValid(QString *error) const
{
    auto fail = [error](const QString &message)
    {
        if (error)
            *error = message;
        return false;
    };
    for (int i = 0; i < ParameterCount; ++i)
    {
        if (!(w[i] >= LowerBounds[i] && w[i] <= UpperBounds[i]))
            return fail(QStringLiteral("w%1 = %2 is outside [%3, %4]")
                            .arg(i)
                            .arg(w[i])
                            .arg(LowerBounds[i])
                            .arg(UpperBounds[i]));
    }
    if (!(desiredRetention > 0.0 && desiredRetention < 1.0))
        return fail(QStringLiteral("Desired retention must be between 0 and 1."));
    if (maximumInterval < 1)
        return fail(QStringLiteral("Maximum interval must be at least one day."));
    for (const auto *steps : {&learningStepsMs, &relearningStepsMs})
    {
        for (qint64 step : *steps)
        {
            if (step <= 0)
                return fail(QStringLiteral("Learning steps must be positive."));
        }
    }
    return true;
}

Scheduler::Scheduler(Parameters parameters)
    : m_p(std::move(parameters)),
      m_decay(-m_p.w[20]),
      m_factor(std::pow(0.9, 1.0 / m_decay) - 1.0)
{
    Q_ASSERT(m_p.isValid());
}

double Scheduler::forgettingCurve(double elapsedDays, double stability) const
{
    return std::pow(1.0 + m_factor * elapsedDays / stability, m_decay);
}

std::optional<double> Scheduler::retrievability(const Memory &card, qint64 nowMs) const
{
    if (!card.lastReviewMs || !card.stability)
        return std::nullopt;
    const qint64 days = std::max<qint64>(0, elapsedWholeDays(*card.lastReviewMs, nowMs));
    return forgettingCurve(static_cast<double>(days), *card.stability);
}

int Scheduler::intervalDays(double stability) const
{
    const double interval =
        stability / m_factor * (std::pow(m_p.desiredRetention, 1.0 / m_decay) - 1.0);
    return std::clamp(roundHalfEven(interval), 1, m_p.maximumInterval);
}

double Scheduler::initialStability(Grade grade) const
{
    return clampStability(m_p.w[g(grade) - 1]);
}

double Scheduler::initialDifficulty(Grade grade, bool clamp) const
{
    const double d = m_p.w[4] - std::exp(m_p.w[5] * (g(grade) - 1)) + 1.0;
    return clamp ? clampDifficulty(d) : d;
}

double Scheduler::nextDifficulty(double difficulty, Grade grade) const
{
    const double delta = -m_p.w[6] * (g(grade) - 3);
    // Linear damping: changes shrink as difficulty approaches 10.
    const double damped = difficulty + (10.0 - difficulty) * delta / 9.0;
    // Mean reversion towards the initial difficulty of an Easy first answer.
    const double target = initialDifficulty(Grade::Easy, false);
    return clampDifficulty(m_p.w[7] * target + (1.0 - m_p.w[7]) * damped);
}

double Scheduler::shortTermStability(double stability, Grade grade) const
{
    double increase = std::exp(m_p.w[17] * (g(grade) - 3 + m_p.w[18])) * std::pow(stability, -m_p.w[19]);
    if (grade != Grade::Again)
        increase = std::max(increase, 1.0);
    return clampStability(stability * increase);
}

double Scheduler::nextStability(double difficulty, double stability, double retrievability,
                                Grade grade) const
{
    const double s = grade == Grade::Again
                         ? forgetStability(difficulty, stability, retrievability)
                         : recallStability(difficulty, stability, retrievability, grade);
    return clampStability(s);
}

double Scheduler::recallStability(double difficulty, double stability, double retrievability,
                                  Grade grade) const
{
    const double hardPenalty = grade == Grade::Hard ? m_p.w[15] : 1.0;
    const double easyBonus = grade == Grade::Easy ? m_p.w[16] : 1.0;
    return stability * (1.0 + std::exp(m_p.w[8]) * (11.0 - difficulty) * std::pow(stability, -m_p.w[9]) * (std::exp((1.0 - retrievability) * m_p.w[10]) - 1.0) * hardPenalty * easyBonus);
}

double Scheduler::forgetStability(double difficulty, double stability,
                                  double retrievability) const
{
    const double longTerm = m_p.w[11] * std::pow(difficulty, -m_p.w[12]) * (std::pow(stability + 1.0, m_p.w[13]) - 1.0) * std::exp((1.0 - retrievability) * m_p.w[14]);
    const double shortTerm = stability / std::exp(m_p.w[17] * m_p.w[18]);
    return std::min(longTerm, shortTerm);
}

std::pair<int, int> Scheduler::fuzzRange(int intervalDays) const
{
    double delta = 1.0;
    for (const auto &range : FuzzRanges)
        delta += range.factor * std::max(std::min(double(intervalDays), range.end) - range.start, 0.0);
    int lo = roundHalfEven(intervalDays - delta);
    int hi = roundHalfEven(intervalDays + delta);
    lo = std::max(2, lo);
    hi = std::min(hi, m_p.maximumInterval);
    lo = std::min(lo, hi);
    return {lo, hi};
}

int Scheduler::fuzzedIntervalDays(int intervalDays, QRandomGenerator *rng) const
{
    if (intervalDays < 2.5)
        return intervalDays;
    const auto [lo, hi] = fuzzRange(intervalDays);
    if (!rng)
        rng = QRandomGenerator::global();
    // generateDouble() is in [0, 1), so each whole day in [lo, hi] is equally likely.
    const int days = static_cast<int>(std::floor(rng->generateDouble() * (hi - lo + 1) + lo));
    return std::min(days, m_p.maximumInterval);
}

ReviewResult Scheduler::review(const Memory &card, Grade grade, qint64 nowMs,
                               QRandomGenerator *rng) const
{
    ReviewResult result;
    result.retrievabilityBefore = retrievability(card, nowMs);

    Memory m = card;
    // A new card is a learning card at its first step with no memory yet.
    if (m.state == State::New)
    {
        m.state = State::Learning;
        m.step = 0;
        m.stability.reset();
        m.difficulty.reset();
    }
    const bool inSteps = m.state == State::Learning || m.state == State::Relearning;
    if (inSteps && !m.step)
        m.step = 0;

    // Memory update.
    const bool sameDay = m.lastReviewMs && elapsedWholeDays(*m.lastReviewMs, nowMs) < 1;
    if (!m.stability || !m.difficulty)
    {
        m.stability = initialStability(grade);
        m.difficulty = initialDifficulty(grade);
    }
    else
    {
        if (sameDay)
        {
            m.stability = shortTermStability(*m.stability, grade);
        }
        else
        {
            const double r = retrievability(m, nowMs).value_or(0.0);
            m.stability = nextStability(*m.difficulty, *m.stability, r, grade);
        }
        m.difficulty = nextDifficulty(*m.difficulty, grade);
    }

    // Scheduling.
    qint64 intervalMs = 0;
    auto graduate = [&]
    {
        m.state = State::Review;
        m.step.reset();
        intervalMs = qint64(intervalDays(*m.stability)) * DayMs;
    };

    if (m.state == State::Review)
    {
        if (grade == Grade::Again && !m_p.relearningStepsMs.isEmpty())
        {
            m.state = State::Relearning;
            m.step = 0;
            intervalMs = m_p.relearningStepsMs[0];
        }
        else
        {
            intervalMs = qint64(intervalDays(*m.stability)) * DayMs;
        }
    }
    else
    {
        const QList<qint64> &steps =
            m.state == State::Learning ? m_p.learningStepsMs : m_p.relearningStepsMs;
        int &step = *m.step;
        // Past the last step can happen if the steps were shortened since.
        if (steps.isEmpty() || (step >= steps.size() && grade != Grade::Again))
        {
            graduate();
        }
        else
        {
            switch (grade)
            {
            case Grade::Again:
                step = 0;
                intervalMs = steps[0];
                break;
            case Grade::Hard:
                if (step == 0 && steps.size() == 1)
                    intervalMs = steps[0] * 3 / 2;
                else if (step == 0)
                    intervalMs = (steps[0] + steps[1]) / 2;
                else
                    intervalMs = steps[step];
                break;
            case Grade::Good:
                if (step + 1 == steps.size())
                {
                    graduate();
                }
                else
                {
                    ++step;
                    intervalMs = steps[step];
                }
                break;
            case Grade::Easy:
                graduate();
                break;
            }
        }
    }

    if (m_p.fuzz && m.state == State::Review)
        intervalMs = qint64(fuzzedIntervalDays(int(intervalMs / DayMs), rng)) * DayMs;

    m.dueMs = nowMs + intervalMs;
    m.lastReviewMs = nowMs;
    result.after = m;
    result.intervalMs = intervalMs;
    return result;
}

} // namespace Fsrs
