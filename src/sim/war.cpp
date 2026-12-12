// war.cpp — the acts of the war, the quota lines, and the war log (see
// war.h).
#include "sim/war.h"

#include "sim/deliveries.h"

const std::vector<WarAct>& war_acts() {
    using enum ItemKind;
    // Each act asks for what its tech tier allows, and pays more than the
    // one before (about 5, 10, 16, 24, 35 and 50 currency a requisition:
    // one for every kRawPerPoint raw resources). Each but the first has a
    // requisition or two needing a tech the act before didn't, so the Shop
    // is where an act starts; the standing quotas pay for it meanwhile.
    static const std::vector<WarAct> acts = {
        {"The call-up",
         "War Office, Home, to the factory-ship. Home is at war. The fighting is far off, past the edge of the "
         "charted sectors, and the Navy holds the front out there. Holding it takes ships, stations and stores, "
         "and the Navy's yards have crews to spare but no ore and no factories. You do. Bring what we ask for to "
         "Home: every crate is shipped out to the front.",
         "The first supply transports are out, plated with your iron and wired with your copper. The Navy says "
         "they reached the front with every crate intact. The War Office is drawing up plans for a proper supply "
         "fleet. Keep the holds full.",
         {
             {"Transport plating", "Plate and gears for the first supply transports", {{IronPlate, 80}, {Gear, 30}}},
             {"Relay wiring", "A ring of relay buoys, to keep Home in touch with the front",
              {{Circuit, 40}, {CopperPlate, 40}}},
         }},
        {"Convoys",
         "A single transport at a time won't keep a front supplied. From now on the stores go out in convoys, "
         "and a convoy needs heavier hulls than iron, and lights and beacons to keep it together on the long run "
         "out.",
         "The convoys are running, steel-hulled and lit end to end. The War Office is standing up a signals "
         "corps: from now on it takes circuits, boards and processors as fast as you can make them.",
         {
             {"Convoy hulls", "Steel plate for the convoy transports", {{Steel, 50}, {IronPlate, 60}}},
             {"Running lights", "Lamps and wiring for the transports", {{Glass, 80}, {CopperPlate, 80}}},
             {"Lane beacons", "Beacons to light the convoy lanes", {{Circuit, 60}, {Glass, 40}}},
         }},
        {"Forward depots",
         "The convoys spend half their time in transit. The Navy wants depots on the way out: stations along "
         "the lanes where the stores can wait for the ships that need them. Frames and steel to build them, "
         "sensors to watch the lanes, and sealant to keep the air in.",
         "The depot line is lit, end to end. A convoy that used to take weeks to reach the front now takes days, "
         "and the Navy has stopped rationing. For the first time since the war began, the front isn't short.",
         {
             {"Depot frames", "Frames and steel for the depot stations", {{StructuralFrame, 25}, {Steel, 30}}},
             {"Lane sensors", "Sensors to watch the lanes from the depots",
              {{Silicon, 100}, {Glass, 60}, {Circuit, 40}}},
             {"Pressure seals", "Sealant and wiring for the depots' crews", {{Plastic, 120}, {CopperPlate, 100}}},
         }},
        {"The drydocks",
         "Depots hold stores; they don't carry them. Home is laying down ships of its own, bigger than any "
         "transport. The drydocks need frames and gears, and every ship needs a navigation computer for the long "
         "jumps out to the front.",
         "Three tenders are off the slips: ships that carry a depot's worth of stores and can find the front on "
         "their own. The Navy is asking for more, and for something bigger.",
         {
             {"Drydock frames", "Frames and gears for the slipways", {{StructuralFrame, 40}, {Gear, 60}}},
             {"Navigation", "A navigation computer for each tender", {{AdvancedCircuit, 60}, {Plastic, 60}}},
         }},
        {"Iridium",
         "The something bigger has a name: a flagship, to command the whole supply fleet from the front. The "
         "jumps out there wear down steel hulls in a season. Iridium plate might last the war, and the tenders "
         "should have it first.",
         "The tenders are re-plated in iridium, with new life support. One made the run to the front and back "
         "twice without a refit. The crews are calling it a miracle; the engineers are calling it your plate.",
         {
             {"Iridium plating", "Iridium plate to re-plate the tenders", {{IridiumPlate, 250}, {Steel, 100}}},
             {"Life support", "Boards and glass for the tenders' life support",
              {{AdvancedCircuit, 40}, {Glass, 160}, {CopperPlate, 120}}},
         }},
        {"The flagship",
         "The War Office has made its choice. Home will build the flagship: an iridium keel, a command computer, "
         "and an observation deck to run the whole supply fleet from. It's the largest thing the colony has ever "
         "built, and all of it has to come from you.",
         "The flagship has sailed for the front, the tenders in line behind it. With it, the supply fleet runs "
         "itself, and the front hasn't gone short since. The war isn't over, but it's a long way off, and Home "
         "is safe. The War Office keeps posting its quotas for as long as the war goes on: every crate still "
         "goes to the front.",
         {
             {"Flagship keel", "The flagship's iridium keel", {{IridiumPlate, 300}, {StructuralFrame, 60}}},
             {"Command computer", "The flagship's command computer", {{Processor, 50}, {AdvancedCircuit, 50}}},
             {"Observation deck", "Glass and wiring for the flagship's observation deck",
              {{Glass, 300}, {CopperPlate, 150}, {Circuit, 80}}},
         }},
    };
    return acts;
}

int war_act_count() {
    return static_cast<int>(war_acts().size());
}

const char* war_epilogue() {
    return "War Office, Home, to the factory-ship. It began with one skiff and a starter stock of ore. It ends with "
           "a supply fleet that runs itself, a line of depots lit from Home to the front, and a flagship in iridium "
           "commanding all of it. Every plate of it came out of your holds. The Navy holds the front because you "
           "kept it supplied, and Home will never go short of what it needs to hold it. Your name goes in the "
           "record of the war, at the top. The quotas keep coming, for as long as you care to keep the yards "
           "busy: the front is grateful for every crate.";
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

const char* Dispatch::title() const {
    return war_acts()[static_cast<std::size_t>(act)].name;
}

const char* Dispatch::text() const {
    const WarAct& a = war_acts()[static_cast<std::size_t>(act)];
    return report ? a.report : a.briefing;
}

std::vector<Dispatch> war_log(const Progress& progress) {
    std::vector<Dispatch> log;
    const int now = progress.act();
    for (int a = 0; a < war_act_count() && a <= now; ++a) {
        log.push_back({a, false});
        if (a < now)
            log.push_back({a, true});
    }
    return log;
}

int war_dispatch_count() {
    return 2 * war_act_count();
}
