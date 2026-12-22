#!/usr/bin/env python3
"""tools/balance/sweep.py — step 4 of the balance analysis: sensitivity
sweeps. Each variant is the game with one knob changed in its own source
(patched into a copy under build-balance/<variant>/, never src/), built and
run through the whole-game model; each row is the model's summary for it.

    tools/balance/sweep.py [--seeds=10] [--hours=30] [--only=a,b] > sweep.out.md

A patch is "file under src/sim:perl substitution"; one that no longer
matches the game's code stops the sweep (fix its pattern), so a sweep never
silently measures the unchanged game. Add a variant by adding a line to
VARIANTS. The --chain rows (deeper production chains) need no rebuild: they
are model options on the base build.
"""
import os
import re
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

# Multiplies every "{ItemName, count}" in a file by a factor (perl).
def times(factor):
    return r's/\{([A-Z][A-Za-z]+), (\d+)\}/"{$1, " . int($2 * %s + 0.5) . "}"/ge' % factor

VARIANTS = [
    ("base", "the game as it is", []),
    ("fuel-cell-1C", "a fuel cell takes 1 carbon (now 2)", ["recipes.cpp:s/\\.in\\(Carbon, 2\\)\\.out\\(FuelCell\\)/.in(Carbon, 1).out(FuelCell)/"]),
    ("fuel-cell-4C", "a fuel cell takes 4 carbon", ["recipes.cpp:s/\\.in\\(Carbon, 2\\)\\.out\\(FuelCell\\)/.in(Carbon, 4).out(FuelCell)/"]),
    ("charge-20", "20 fuel cells a thruster a jump (now 10)", ["building.h:s/kThrusterCharge = 10;/kThrusterCharge = 20;/"]),
    ("charge-5", "5 fuel cells a thruster a jump", ["building.h:s/kThrusterCharge = 10;/kThrusterCharge = 5;/"]),
    ("field-x2", "fields hold 2x a minor deposit (now 4x)", ["reserves.h:s/kFieldReserveFactor = 4;/kFieldReserveFactor = 2;/"]),
    ("field-x8", "fields hold 8x a minor deposit", ["reserves.h:s/kFieldReserveFactor = 4;/kFieldReserveFactor = 8;/"]),
    ("carbon-x2", "sectors' carbon doubled (fields and minor deposits)", ["reserves.h:s/kSectorReserves = \\{10'500, 1800, 1650, 2550, 1500\\}/kSectorReserves = {10'500, 1800, 1650, 5100, 1500}/"]),
    ("acts-x2", "every requisition asks for twice as much", ["war.cpp:" + times(2)]),
    ("acts-x4", "every requisition asks for four times as much", ["war.cpp:" + times(4)]),
    ("quota-growth-1", "quotas grow 1 x sqrt(earned) (now 2)", ["deliveries.h:s/kQuotaGrowth = 2.0;/kQuotaGrowth = 1.0;/"]),
    ("quota-growth-3", "quotas grow 3 x sqrt(earned)", ["deliveries.h:s/kQuotaGrowth = 2.0;/kQuotaGrowth = 3.0;/"]),
    ("quota-max-30", "quotas pay at most 30 (now 60)", ["deliveries.h:s/kQuotaMaxPoints = 60;/kQuotaMaxPoints = 30;/"]),
    ("quota-max-120", "quotas pay at most 120", ["deliveries.h:s/kQuotaMaxPoints = 60;/kQuotaMaxPoints = 120;/"]),
    ("quota-share-0.5", "a quota may take half a minor deposit of an ore (now a quarter)", ["deliveries.h:s/kQuotaMaxSectorShare = 0.25;/kQuotaMaxSectorShare = 0.5;/"]),
    ("research-1.3", "each research level 1.3x the last (now 1.5)", ["deliveries.h:s/kResearchCostGrowth = 1.5;/kResearchCostGrowth = 1.3;/"]),
    ("research-1.2", "each research level 1.2x the last", ["deliveries.h:s/kResearchCostGrowth = 1.5;/kResearchCostGrowth = 1.2;/"]),
    ("research-step-5", "each research level +5% (now +10%)", ["deliveries.h:s/kResearchStepPercent = 10;/kResearchStepPercent = 5;/"]),
    ("layouts-x2", "every ship layout costs twice as much", ["ship_layout.cpp:" + times(2)]),
    ("layouts-x0.5", "every ship layout costs half", ["ship_layout.cpp:" + times(0.5)]),
    ("stores-glass-last", "Stores' most advanced good is glass, not plastic (line reordered)", ["war.cpp:s/\\{CopperPlate, Glass, Silicon, Plastic\\}/{Plastic, Silicon, CopperPlate, Glass}/"]),
    ("raw-per-point-20", "a delivery pays 1 per 20 raw (now 25)", ["deliveries.h:s/kRawPerPoint = 25.0;/kRawPerPoint = 20.0;/"]),
]
CHAINS = [
    ("chain+1", "chains 1 tier deeper (x1.5 raw, x2 machine time per good of depth 2+)", ["--chain=1"]),
    ("chain+2", "chains 2 tiers deeper (x2.25 raw, x4 machine time)", ["--chain=2"]),
    ("chain+3", "chains 3 tiers deeper (x3.4 raw, x8 machine time)", ["--chain=3"]),
    ("chain+2-time", "2 tiers deeper, machine time only (x1 raw, x4 machine time)", ["--chain=2", "--chain-raw=1"]),
]

def run(cmd):
    r = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)
    if r.returncode != 0:
        sys.stderr.write(r.stdout + r.stderr)
        raise SystemExit(f"failed: {' '.join(cmd)}")
    return r.stdout

def summaries(text):
    out = {}
    for line in text.splitlines():
        if line.startswith("SUMMARY "):
            kv = dict(p.split("=", 1) for p in line.split()[1:])
            out[kv["strategy"]] = kv
    return out

def hms(s):
    try:
        s = float(s)
    except ValueError:
        return "-"
    if s != s:
        return "-"
    s = int(round(s))
    return f"{s // 3600}h{(s % 3600) // 60:02d}" if s >= 3600 else f"{s // 60}m{s % 60:02d}"

def main():
    seeds, hours, only = "10", "30", None
    for a in sys.argv[1:]:
        if a.startswith("--seeds="): seeds = a.split("=", 1)[1]
        elif a.startswith("--hours="): hours = a.split("=", 1)[1]
        elif a.startswith("--only="): only = set(a.split("=", 1)[1].split(","))
    rows = []
    for name, desc, patches in VARIANTS:
        if only and name not in only: continue
        if name == "base" and not patches:
            run(["tools/balance/build.sh"])
            exe = "build-balance/base/bin/model"
        else:
            run(["tools/balance/build.sh", name] + patches)
            exe = f"build-balance/{name}/bin/model"
        sys.stderr.write(f"{name}...\n")
        rows.append((name, desc, summaries(run([exe, f"--seeds={seeds}", f"--hours={hours}", "--summary-only"]))))
    for name, desc, args in CHAINS:
        if only and name not in only: continue
        sys.stderr.write(f"{name}...\n")
        rows.append((name, desc, summaries(run(["build-balance/base/bin/model", f"--seeds={seeds}", f"--hours={hours}", "--summary-only"] + args))))

    print("# Sensitivity sweeps\n")
    print(f"Generated by `tools/balance/sweep.py`: each variant is the game with one knob patched in its source, run "
          f"through the whole-game model ({seeds} seeds, up to {hours} h each). Medians over seeds; victory times "
          "over the seeds that won (\"n/N won\").\n")
    strategies = ["freight", "pin", "hopper", "sprawl", "nojump"]
    for strat in strategies:
        print(f"## {strat}\n")
        print("| variant | change | act 3 | act 5 | victory (won) | all techs | earned at 2 h | at 6 h | final | research M/A | map 90% mined | income stops | fuel share of carbon |")
        print("|---|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
        for name, desc, s in rows:
            k = s.get(strat)
            if not k: continue
            print(f"| {name} | {desc} | {hms(k['act3'])} | {hms(k['act5'])} | {hms(k['victory'])} ({k['victories']}/{k['seeds']}) | "
                  f"{hms(k['alltechs'])} | {k['earned2h']} | {k['earned6h']} | {k['earned']} | {k['research_mining']}/{k['research_assembly']} | "
                  f"{hms(k['map90'])} | {hms(k['income_stops'])} | {float(k['fuel_share']) * 100:.0f}% |")
        print()

if __name__ == "__main__":
    main()
