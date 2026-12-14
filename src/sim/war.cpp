// war.cpp — the acts of the war and the quota lines (see war.h).
#include "sim/war.h"

#include "sim/deliveries.h"

// Placeholder story text for every briefing, report and the epilogue, until
// the real plot is written.
static constexpr const char* kPlaceholderStory =
    "This is a placeholder that explains the plot behind the game. It is meant to be very exciting and give lore "
    "about why you need to deliver items through providers.";

const std::vector<WarAct>& war_acts() {
    using enum ItemKind;
    // Each act asks for what its tech tier allows, and pays more than the
    // one before (about 5, 10, 16, 24, 35 and 50 currency a requisition:
    // one for every kRawPerPoint raw resources). Each but the first has a
    // requisition or two needing a tech the act before didn't, so the Shop
    // is where an act starts; the standing quotas pay for it meanwhile.
    static const std::vector<WarAct> acts = {
        {"Placeholder act 1 title",
         kPlaceholderStory,
         kPlaceholderStory,
         {
             {"Placeholder requisition 1.1", "Placeholder one-line description of what this requisition is for",
              {{IronPlate, 80}, {Gear, 30}}},
             {"Placeholder requisition 1.2", "Placeholder one-line description of what this requisition is for",
              {{Circuit, 40}, {CopperPlate, 40}}},
         }},
        {"Placeholder act 2 title",
         kPlaceholderStory,
         kPlaceholderStory,
         {
             {"Placeholder requisition 2.1", "Placeholder one-line description of what this requisition is for",
              {{Steel, 50}, {IronPlate, 60}}},
             {"Placeholder requisition 2.2", "Placeholder one-line description of what this requisition is for",
              {{Glass, 80}, {CopperPlate, 80}}},
             {"Placeholder requisition 2.3", "Placeholder one-line description of what this requisition is for",
              {{Circuit, 60}, {Glass, 40}}},
         }},
        {"Placeholder act 3 title",
         kPlaceholderStory,
         kPlaceholderStory,
         {
             {"Placeholder requisition 3.1", "Placeholder one-line description of what this requisition is for",
              {{StructuralFrame, 25}, {Steel, 30}}},
             {"Placeholder requisition 3.2", "Placeholder one-line description of what this requisition is for",
              {{Silicon, 100}, {Glass, 60}, {Circuit, 40}}},
             {"Placeholder requisition 3.3", "Placeholder one-line description of what this requisition is for",
              {{Plastic, 120}, {CopperPlate, 100}}},
         }},
        {"Placeholder act 4 title",
         kPlaceholderStory,
         kPlaceholderStory,
         {
             {"Placeholder requisition 4.1", "Placeholder one-line description of what this requisition is for",
              {{StructuralFrame, 40}, {Gear, 60}}},
             {"Placeholder requisition 4.2", "Placeholder one-line description of what this requisition is for",
              {{AdvancedCircuit, 60}, {Plastic, 60}}},
         }},
        {"Placeholder act 5 title",
         kPlaceholderStory,
         kPlaceholderStory,
         {
             {"Placeholder requisition 5.1", "Placeholder one-line description of what this requisition is for",
              {{IridiumPlate, 250}, {Steel, 100}}},
             {"Placeholder requisition 5.2", "Placeholder one-line description of what this requisition is for",
              {{AdvancedCircuit, 40}, {Glass, 160}, {CopperPlate, 120}}},
         }},
        {"Placeholder act 6 title",
         kPlaceholderStory,
         kPlaceholderStory,
         {
             {"Placeholder requisition 6.1", "Placeholder one-line description of what this requisition is for",
              {{IridiumPlate, 300}, {StructuralFrame, 60}}},
             {"Placeholder requisition 6.2", "Placeholder one-line description of what this requisition is for",
              {{Processor, 50}, {AdvancedCircuit, 50}}},
             {"Placeholder requisition 6.3", "Placeholder one-line description of what this requisition is for",
              {{Glass, 300}, {CopperPlate, 150}, {Circuit, 80}}},
         }},
    };
    return acts;
}

int war_act_count() {
    return static_cast<int>(war_acts().size());
}

const char* war_epilogue() {
    return kPlaceholderStory;
}

const std::vector<QuotaLine>& quota_lines() {
    using enum ItemKind;
    // Two lines from the start, drawing mostly on different ores: the
    // yards on iron (and iridium, and a little carbon in steel), stores on
    // copper, silica and carbon. Never fuel cells, which the fleet jumps
    // on: a provider fed from the bridge would hand over its jump fuel.
    static const std::vector<QuotaLine> lines = {
        {"Fleet yards", "Hulls and plating for the Navy's ships",
         {IronPlate, Gear, Steel, StructuralFrame, IridiumPlate}, -1},
        {"Stores", "Wire, glass and plastic for the front's stations and crews",
         {CopperPlate, Glass, Silicon, Plastic}, -1},
        {"Signals corps", "Circuits and computers for the Navy's ships and stations",
         {Circuit, AdvancedCircuit, Processor}, 1},
    };
    return lines;
}

int quota_line_count() {
    return static_cast<int>(quota_lines().size());
}

