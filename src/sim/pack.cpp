#include "sim/pack.h"

#include <cassert>

bool Pack::can_hand_craft(const Recipe& recipe) const {
    return recipe.hand_craftable && progress->unlocked(recipe) && inventory.has(recipe.inputs);
}

bool Pack::queue_craft(const Recipe& recipe) {
    if (!can_hand_craft(recipe))
        return false;
    const bool taken = inventory.take(recipe.inputs);
    assert(taken);
    (void)taken;
    queue.push_back({&recipe, 0});
    return true;
}

bool Pack::cancel_craft(std::size_t index) {
    if (index >= queue.size())
        return false;
    inventory.add(queue[index].recipe->inputs);
    queue.erase(queue.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

bool Pack::craft_waits_for_room() const {
    return !queue.empty() && queue.front().elapsed >= queue.front().recipe->ticks &&
           !inventory.fits(queue.front().recipe->outputs);
}

void Pack::tick() {
    if (queue.empty())
        return;
    CraftJob& job = queue.front();
    if (job.elapsed < job.recipe->ticks)
        ++job.elapsed;
    if (job.elapsed < job.recipe->ticks || !inventory.fits(job.recipe->outputs))
        return;
    inventory.add(job.recipe->outputs);
    hand_crafted.add(job.recipe->outputs);
    queue.pop_front();
}
