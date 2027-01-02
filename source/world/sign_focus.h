#pragma once

namespace tt::world {

// Old 3DS samples the lettering on the two priority signs one mip finer.
// The ranking can change while all four affected meshes stay resident.
struct SignFocus {
    int ids[2] = {-1, -1};

    bool contains(int id) const { return id >= 0 && (id == ids[0] || id == ids[1]); }

    template<class Model>
    static void apply(Model& model, bool focused) {
        model.setSignLodBias(focused ? -1.0f : 0.0f);
        // A texture shared with a batch requesting finer filtering keeps it.
        if (!focused) model.applyAnisoLodBias();
    }

    template<class Model>
    void update(SignFocus next, const bool* resident, Model* models) {
        for (int id : ids)
            if (id >= 0 && !next.contains(id) && resident[id]) apply(models[id], false);
        for (int id : next.ids)
            if (id >= 0 && !contains(id) && resident[id]) apply(models[id], true);
        *this = next;
    }
};

} // namespace tt::world
