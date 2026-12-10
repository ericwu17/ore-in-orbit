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
        {"First pickets",
         "War Office, Home, to the factory-ship. Pirate pickets have been sighted at the edge of the charted "
         "sectors, and the outer colonies have gone quiet. Home is raising a guard. We have yards and crews, but "
         "no ore and no factories to spare. You do. Bring what we ask for to Home: every crate goes to the front.",
         "The first picket boats are out, plated with your iron and wired with your copper. Two pirate scouts "
         "turned back at the sight of them. The War Office is drawing up plans for a real fleet. Keep the holds "
         "full.",
         {
             {"Picket hull plating", "Plate and gears for the first picket boats", {{IronPlate, 80}, {Gear, 30}}},
             {"Relay wiring", "A ring of relay buoys, to see raiders coming", {{Circuit, 40}, {CopperPlate, 40}}},
         }},
        {"Raider season",
         "Raiders hit the convoy lanes last night: pirates behind shields, who shoot out a ship's engines and "
         "strip it where it sits. Picket plate won't stop them. The guard needs steel for armor, and focus "
         "crystals for its lasers.",
         "Armored patrols now ride with every convoy, and their lasers cut through raider shields. The lanes are "
         "open again. The War Office is standing up a signals corps: from now on it takes circuits, boards and "
         "processors as fast as you can make them.",
         {
             {"Armor plate", "Steel plate for the convoy escorts", {{Steel, 50}, {IronPlate, 60}}},
             {"Gunnery crystals", "Focus crystals for the escorts' lasers", {{FocusCrystal, 15}, {Glass, 30}}},
             {"Patrol beacons", "Beacons to light the convoy lanes", {{Circuit, 60}, {Glass, 40}}},
         }},
        {"Holding the line",
         "The clans have stopped raiding and started fighting. Gunships, with heavy lasers and missiles, are "
         "pushing into the inner sectors. The guard will build a line of gun platforms across the approaches to "
         "Home: frames and steel to build them, sensors to aim them, and sealant to keep the air in.",
         "The platform line is lit. A gunship squadron ran into it and lost two ships before it turned. For the "
         "first time since the war began, the front hasn't moved.",
         {
             {"Gun platforms", "Frames and steel for the platform line", {{StructuralFrame, 25}, {Steel, 30}}},
             {"Targeting sensors", "Sensors to aim the platforms' guns", {{Silicon, 100}, {Glass, 60}, {Circuit, 40}}},
             {"Pressure seals", "Sealant and wiring for the platforms' crews", {{Plastic, 120}, {CopperPlate, 100}}},
         }},
        {"The drydocks",
         "Platforms hold ground; they don't take it back. Home is laying down warships of its own. The drydocks "
         "need frames and gears, and every warship needs a fire-control computer.",
         "Three frigates are off the slips, with fire control that lands a shot through a corsair's flak. The "
         "clans are pulling back to the outer sectors. Scouts say they're gathering around something big.",
         {
             {"Drydock frames", "Frames and gears for the slipways", {{StructuralFrame, 40}, {Gear, 60}}},
             {"Fire control", "A fire-control computer for each frigate", {{AdvancedCircuit, 60}, {Plastic, 60}}},
         }},
        {"Iridium",
         "The something big has a name: a Dreadnought, a capital ship behind four shields, with a beam that cuts "
         "a bridge in two. The clans have rallied to it. Nothing Home has can take one hit from it. Iridium "
         "armor might.",
         "The frigates are re-armored in iridium, with new shield lenses. In the first clash one took a full "
         "beam and limped home. The crews are calling it a miracle; the engineers are calling it your plate.",
         {
             {"Iridium armor", "Iridium plate to re-armor the frigates", {{IridiumPlate, 250}, {Steel, 100}}},
             {"Shield lenses", "Lenses and boards for the frigates' shields",
              {{FocusCrystal, 40}, {AdvancedCircuit, 30}}},
         }},
        {"The flagship",
         "The War Office has made its choice. Home will build a flagship to face the Dreadnought: an iridium "
         "keel, a battle computer, and a main battery with the biggest lenses ever ground. It's the largest thing "
         "the colony has ever built, and all of it has to come from you.",
         "The flagship has sailed, the frigates in line behind it. The clans' fleet broke before it, and their "
         "Dreadnoughts scattered to the dark sectors, where the fight goes on. The war isn't won, but Home is "
         "safe. The War Office keeps posting its quotas for as long as the fleet fights: every crate still goes "
         "to the front.",
         {
             {"Flagship keel", "The flagship's iridium keel", {{IridiumPlate, 300}, {StructuralFrame, 60}}},
             {"Battle computer", "The flagship's battle computer", {{Processor, 50}, {AdvancedCircuit, 50}}},
             {"Main battery", "Lenses for the flagship's main guns", {{FocusCrystal, 50}, {Glass, 200}}},
         }},
    };
    return acts;
}

int war_act_count() {
    return static_cast<int>(war_acts().size());
}

const std::vector<QuotaLine>& quota_lines() {
    using enum ItemKind;
    // Two lines from the start, drawing mostly on different ores: the
    // yards on iron (and iridium, and a little carbon in steel), munitions
    // on copper, silica and carbon. Never fuel cells, which the fleet
    // jumps on: a provider fed from the bridge would hand over its jump
    // fuel. Munitions moves on to the ammunition of weapons the fleet
    // finds, as it finds them.
    static const std::vector<QuotaLine> lines = {
        {"Fleet yards", "Hull and armor for the guard's ships",
         {IronPlate, Gear, Steel, StructuralFrame, IridiumPlate}, -1},
        {"Munitions", "Lenses, crystals and ammunition for the guard's guns",
         {CopperPlate, Glass, FocusCrystal, Silicon, Plastic, IonCell, FlakShell, Missile, IridiumLens}, -1},
        {"Signals corps", "Circuits and computers for the guard's ships and stations",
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
