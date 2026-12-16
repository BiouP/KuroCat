#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>

enum class CodexPhase { Idle, Working, Finishing };

struct CodexFrame {
    CodexPhase phase = CodexPhase::Idle;
    double elapsed = 0;

    static constexpr double WorkCycleDuration = 4.85;
    static constexpr double FinishDuration = 1.75;
};

// Each Codex turn has its own entry, so one chat finishing cannot stop another's animation.
class CodexTurnState {
public:
    static constexpr std::size_t MessageCapacity = 256;

    bool receive(std::string_view message, double time) {
        if (message.size() >= MessageCapacity) return false;
        const auto separator = message.find(' ');
        if (separator == message.npos) return false;
        const auto event = message.substr(0, separator);
        const auto id = message.substr(separator + 1);
        const auto colon = id.find(':');
        if (event == "close") {
            if (!validId(id)) return false;
        } else if (colon == id.npos || !validId(id.substr(0, colon)) || !validId(id.substr(colon + 1))) {
            return false;
        }
        expireTurns(time);
        if (event == "start") {
            if (turns_.empty()) startedAt_ = time;
            turns_[std::string(id)] = time;
            previewAt_ = finishedAt_ = -1;
        } else if (event == "stop" || event == "interrupt") {
            if (turns_.erase(std::string(id)) && turns_.empty() && event == "stop") finishedAt_ = time;
        } else if (event == "close") {
            for (auto turn = turns_.begin(); turn != turns_.end();) {
                if (turn->first.compare(0, id.size(), id) == 0 && turn->first.size() > id.size()
                    && turn->first[id.size()] == ':') turn = turns_.erase(turn);
                else ++turn;
            }
        } else {
            return false;
        }
        return true;
    }

    void preview(double time) {
        expireTurns(time);
        if (!turns_.empty()) return;
        finishedAt_ = -1;
        previewAt_ = time;
    }

    CodexFrame frame(double time) {
        expireTurns(time);
        if (!turns_.empty()) return {CodexPhase::Working, time - startedAt_};
        if (time - finishedAt_ < CodexFrame::FinishDuration && finishedAt_ >= 0) {
            return {CodexPhase::Finishing, time - finishedAt_};
        }
        if (previewAt_ >= 0) {
            const double elapsed = time - previewAt_;
            if (elapsed < CodexFrame::WorkCycleDuration) return {CodexPhase::Working, elapsed};
            if (elapsed < CodexFrame::WorkCycleDuration + CodexFrame::FinishDuration) return {CodexPhase::Finishing, elapsed - CodexFrame::WorkCycleDuration};
            previewAt_ = -1;
        }
        return {};
    }

private:
    // End hooks can be lost when Codex exits. Hidden windows may skip frame() for hours.
    void expireTurns(double time) {
        for (auto turn = turns_.begin(); turn != turns_.end();) {
            if (time - turn->second > 6 * 60 * 60) turn = turns_.erase(turn);
            else ++turn;
        }
    }

    static bool validId(std::string_view id) {
        return !id.empty() && id.size() <= 100 &&
            id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") == id.npos;
    }

    std::unordered_map<std::string, double> turns_;
    double startedAt_ = 0;
    double finishedAt_ = -1;
    double previewAt_ = -1;
};
