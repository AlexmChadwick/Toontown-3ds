// Host regression for counted quest posters. See reference.py for the
// original Quests.py calls that produced each tab-separated field.
#include "quest/quest_text.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>

using namespace tt::quest;

int main(int argc, char** argv) {
    std::ifstream input(argc > 1 ? argv[1] : "tools/poster_test/vectors.tsv");
    assert(input);
    int checked = 0;
    std::string row;
    while (std::getline(input, row)) {
        std::istringstream data(row);
        std::string fields[11];
        for (auto& field : fields) assert(std::getline(data, field, '\t'));
        const int id = std::stoi(fields[0]);
        const int count = std::stoi(fields[1]);
        const QuestDef* q = findQuest(id);
        assert(q && numQuestItems(*q) == count);
        char text[256];
        auto check = [&](int column) {
            if (fields[column] != text) {
                std::fprintf(stderr, "Task %d column %d expected [%s], got [%s]\n",
                             id, column, fields[column].c_str(), text);
                std::abort();
            }
        };
        objective(*q, text, sizeof text);
        check(2);
        locationName(*q, text, sizeof text);
        check(3);
        questString(*q, text, sizeof text);
        check(4);
        chooseString(*q, text, sizeof text);
        check(5);
        headline(*q, false, text, sizeof text);
        check(6);
        assert(posterInfo(*q, 1000, false, text, sizeof text) > 0);
        int column = 7;
        for (int have : {0, count - 1, count, count + 1}) {
            assert(isComplete(*q, have) == (have >= count));
            progressString(*q, have, text, sizeof text);
            check(column++);
        }
        headline(*q, true, text, sizeof text);
        assert(!std::strcmp(text, str(kS_QuestPosterComplete)));
        for (int npc : {1000, 2001, 5313}) {
            char destination[256];
            assert(npcDestination(npc, destination, sizeof destination) > 0);
            posterInfo(*q, npc, true, text, sizeof text);
            assert(!std::strcmp(text, destination));
        }
        ++checked;
    }
    assert(checked == 104);
    std::printf("%d counted quest captions, locations, progress and hand-ins passed\n", checked);
}
