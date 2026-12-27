# Fishing on 3DS

## 1. Choosing a spot

The pinned server generates ponds without fishing spots. In that case
`world/fishing.cpp` uses the current place's baked anchors for practice.
A server that supplies spots takes precedence over those anchors. Approach
a spot within 2 units while grounded. A second attempt requires moving
more than 3.2 units away first.

## 2. Entering and leaving

Practice starts immediately. A server seat needs a successful
`requestEnter` followed by `setOccupied` for our avatar on that spot.
The panel stays closed while requesting. A late grant after the three
second timeout is released. If the transport queue is full on forced
cancellation, retry on subsequent updates while we still own that spot
in the same zone. A server exit movie, loss of ownership or spot removal
starts packing up without sending an exit back.

## 3. Casting

Hold A and release, or drag down from Cast. A charge below 8 percent
returns to Ready. The Circle Pad and D-Pad aim up to 50 degrees each way.
B cancels a charge and otherwise leaves. Touch Exit always leaves.
A server cast checks the latest bait cost and capacity, then starts the
flight only if the transport accepts `doCast`.

A practice cast that lands outside the pond radius plus 3 units misses.
Otherwise the bite takes 2 to 6 seconds. A server cast waits for a
`PullIn` movie, with a 45 second timeout after landing. Movies have no
cast identifier. Only Casting and Waiting accept a result for our spot.

## 4. Bucket ownership

Only a completed practice fish catch adds one to the 20-fish practice
bucket. A new visit starts empty. Practice never changes the owner's
bucket, collection or jellybeans. A server catch updates the catch card.
The owner fields determine the real bucket and balance. The client
stores up to 40 fish. An incomplete update or unequal genus, species
and weight counts leave the previous bucket intact.

## 5. Cleanup

The end of a visit retires the four models, up to nine hand tracks and
two splash sounds. Closing the touch panel releases the dock atlas and
discards gestures. Model retirement waits for submitted GPU work.
The catch photos and trophies are shared with the album. They retire
after an unused frame, including during loading and at the front end.

## 6. Verification

Run `flock /workspace/.native-build.lock bash tools/fishing_test/run.sh`
on the shared Linux builder. The tests use the production controller,
panel input, player, network fields and rules with simulated device
resources and a recording transport. Server spot tests use fixtures.
The pinned server supports the practice path only.

`tools/gen_fish_tables.py` reads the pinned FishGlobals, FishingTargetGlobals
and localizer data for the species, rods, catch probabilities, water
levels and target regions in `source/world/fish_tables.*`.
