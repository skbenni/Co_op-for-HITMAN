#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <utility>
#include <vector>

namespace coop {

// What the partner did for the mission (items picked up, script steps), applied here in the order
// they did it: an item goes before the step that uses it. Action needs questItem (empty for a
// step), until, retryAt, requested (the inventory was asked and is streaming it in) and rejected
// (the inventory said no).
//
// Nothing is dropped untried. A step that waited behind something slow still gets its try. A mission
// item that can't be given in time (our 47 is down, a cutscene, still loading) is set aside and
// tried again until it works: the world's copy is already gone, so losing it would leave our player
// unable to finish the mission.
template <class Action>
class MissionQueue {
public:
    static constexpr double c_Retry = 0.1;     // between tries of the action in front
    static constexpr double c_LateRetry = 1.0; // between tries of an item set aside

    void Push(Action p_Action) { m_Queue.push_back(std::move(p_Action)); }
    size_t Size() const { return m_Queue.size() + m_Late.size(); }
    size_t Late() const { return m_Late.size(); }

    void Clear() {
        m_Queue.clear();
        m_Late.clear();
        ++m_Generation;
    }

    template <class Match>
    Action* Find(Match&& p_Match) {
        if (const auto s_It = std::ranges::find_if(m_Queue, p_Match); s_It != m_Queue.end())
            return &*s_It;
        const auto s_It = std::ranges::find_if(m_Late, p_Match);
        return s_It == m_Late.end() ? nullptr : &*s_It;
    }

    // p_Try applies an action and says whether it is done; it may Clear() this queue (the scene
    // went). p_Commit finishes an item the inventory never confirmed. p_GiveUp hears of a dropped step.
    template <class Try, class Commit, class GiveUp>
    void Run(double p_Now, Try&& p_Try, Commit&& p_Commit, GiveUp&& p_GiveUp) {
        const uint64_t s_Generation = m_Generation;

        for (int i = 0; i < 32 && !m_Queue.empty() && m_Queue.front().retryAt <= p_Now; ++i) {
            Action s_Action = std::move(m_Queue.front());
            m_Queue.pop_front();
            const bool s_Done = Step(s_Action, p_Now, p_Try, p_Commit);

            if (s_Generation != m_Generation)
                return;
            if (s_Done)
                continue;

            if (p_Now < s_Action.until || Asked(s_Action)) {
                s_Action.retryAt = p_Now + c_Retry;
                m_Queue.push_front(std::move(s_Action));
                break;
            }

            if (s_Action.questItem.empty()) {
                p_GiveUp(s_Action);
                continue;
            }

            s_Action.retryAt = p_Now + c_LateRetry;
            m_Late.push_back(std::move(s_Action));
        }

        for (size_t i = 0; i < m_Late.size();) {
            if (m_Late[i].retryAt > p_Now) {
                ++i;
                continue;
            }

            Action s_Action = std::move(m_Late[i]);
            m_Late.erase(m_Late.begin() + static_cast<std::ptrdiff_t>(i));
            const bool s_Done = Step(s_Action, p_Now, p_Try, p_Commit);

            if (s_Generation != m_Generation)
                return;
            if (s_Done)
                continue;

            s_Action.retryAt = p_Now + (Asked(s_Action) ? c_Retry : c_LateRetry);
            m_Late.insert(m_Late.begin() + static_cast<std::ptrdiff_t>(i), std::move(s_Action));
            ++i;
        }
    }

private:
    static bool Asked(const Action& p_Action) { return p_Action.requested || p_Action.rejected; }

    template <class Try, class Commit>
    static bool Step(Action& p_Action, double p_Now, Try& p_Try, Commit& p_Commit) {
        if (!Asked(p_Action) || p_Now < p_Action.until)
            return p_Try(p_Action);

        p_Commit(p_Action);
        return true;
    }

    std::deque<Action> m_Queue;
    std::vector<Action> m_Late;
    uint64_t m_Generation = 0;
};

}
