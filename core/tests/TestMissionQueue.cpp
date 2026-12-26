#include "TestFramework.h"
#include "coop/MissionQueue.h"

#include <string>
#include <vector>

namespace {
struct Action {
    std::string questItem, step;
    double until = 0.0, retryAt = 0.0;
    bool requested = false, rejected = false;
};

struct Game {
    coop::MissionQueue<Action> queue;
    std::vector<std::string> log;
    bool canTake = true, accepts = true, confirms = true, stepsWork = true, clears = false;
    int asked = 0;

    void Item(double p_Until) { queue.Push({ .questItem = "laptop", .until = p_Until }); }
    void Step(const char* p_Name, double p_Until) { queue.Push({ .step = p_Name, .until = p_Until }); }

    void Run(double p_Now) {
        queue.Run(p_Now, [&](Action& p_Action) {
            if (clears) {
                queue.Clear();
                return false;
            }
            if (p_Action.questItem.empty()) {
                if (stepsWork)
                    log.push_back(p_Action.step);
                return stepsWork;
            }
            if (p_Action.requested) {
                if (confirms)
                    log.push_back("got it");
                return confirms;
            }
            if (!canTake)
                return false;
            ++asked;
            if (!accepts) {
                if (!p_Action.rejected)
                    p_Action.until = p_Now + 2.0;
                p_Action.rejected = true;
                return false;
            }
            p_Action.rejected = false;
            p_Action.requested = true;
            p_Action.until = p_Now + 3.0;
            return false;
        }, [&](Action&) { log.push_back("commit"); }, [&](Action& p_Action) { log.push_back("dropped " + p_Action.step); });
    }

    void RunFor(double p_From, double p_To) {
        for (int i = 0; p_From + i * 0.05 <= p_To; ++i)
            Run(p_From + i * 0.05);
    }
};

using Log = std::vector<std::string>;
}

TEST(MissionQueue_TheItemComesBeforeTheStepThatUsesIt) {
    Game g;
    g.Item(10);
    g.Step("use it", 10);
    g.Run(0);
    CHECK(g.log.empty()); // still streaming in
    g.RunFor(0.05, 1);
    CHECK((g.log == Log { "got it", "use it" }));
    CHECK(g.asked == 1);
}

// The partner took the laptop while our 47 was in a cutscene for longer than the wait.
TEST(MissionQueue_AnItemWeCouldNotTakeInTimeIsGivenLater) {
    Game g;
    g.canTake = false;
    g.Item(10);
    g.RunFor(0, 60);
    CHECK(g.log.empty() && g.queue.Late() == 1);
    CHECK(g.queue.Find([](const Action& a) { return a.questItem == "laptop"; }) != nullptr);
    g.canTake = true;
    g.RunFor(60, 63);
    CHECK((g.log == Log { "got it" }));
    CHECK(g.queue.Size() == 0 && g.asked == 1);
}

TEST(MissionQueue_StepsBehindABlockedItemStillGetTheirTry) {
    Game g;
    g.canTake = false;
    g.Item(10);
    g.Step("a", 10);
    g.Step("b", 10);
    g.RunFor(0, 11);
    CHECK((g.log == Log { "a", "b" }));
    CHECK(g.queue.Late() == 1);
}

TEST(MissionQueue_ARefusedItemStillMovesTheObjectiveOn) {
    Game g;
    g.accepts = false;
    g.Item(10);
    g.Step("next", 10);
    g.RunFor(0, 1.5);
    CHECK(g.log.empty() && g.asked > 1); // asked again meanwhile
    g.RunFor(1.55, 3);
    CHECK((g.log == Log { "commit", "next" }));
}

TEST(MissionQueue_AnUnconfirmedItemIsCommittedOnce) {
    Game g;
    g.confirms = false;
    g.Item(10);
    g.RunFor(0, 20);
    CHECK((g.log == Log { "commit" }));
    CHECK(g.queue.Size() == 0);
}

TEST(MissionQueue_AStepThatNeverWorksIsDroppedAndDoesNotHoldTheRest) {
    Game g;
    g.stepsWork = false;
    g.Step("broken", 10);
    g.Step("also", 10);
    g.RunFor(0, 9.5);
    CHECK(g.log.empty());
    g.RunFor(9.55, 10.5);
    CHECK((g.log == Log { "dropped broken", "dropped also" }));
}

TEST(MissionQueue_ASceneGoneDuringATryLeavesNothingBehind) {
    Game g;
    g.clears = true;
    g.Item(10);
    g.Step("a", 10);
    g.Run(0);
    CHECK(g.queue.Size() == 0);

    g.clears = g.canTake = false;
    g.Item(1);
    g.RunFor(0, 2);
    CHECK(g.queue.Late() == 1);
    g.clears = true;
    g.RunFor(2, 4);
    CHECK(g.queue.Size() == 0);
}
