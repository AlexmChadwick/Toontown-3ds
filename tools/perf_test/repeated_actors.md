# Repeat generation and costume recovery

Use a local district with two anchored NPCs. Generate the first ID sixteen
times in one interest, then generate the second. Both must be visible.
Despawn the first. Expect one NPC and one bound look. Repeat the first
generation with a new outfit while the look table has no free slot.
The refreshed actor must use the fallback if acquisition fails. The
previous outfit must have no remaining reference from this NPC.

For a loader test, fill the Toon cache to its existing 4 MiB limit with
referenced parts and try to load a different head and shirt. Check that
neither job stays pending after the refusal. Release the look and clear
space. A second request for the same keys in the release frame must
still be denied. Advance the frame fence, reacquire the same keys and
pump the loader. Expect two queued jobs followed by two ready slots.
Repeat with a nonexistent file. It must stay failed on reacquisition.
Check that cold-start fallback initialization exits on a refused head
instead of waiting for a load with no pending job.

## Trolley purchase stage

Ride the TTC trolley twice without restarting. Choose Race Game both
times, finish each game and wait at least four seconds in the purchase
room. Capture both eyes while waiting for the other riders. The wall
and floor should appear on both visits. Neither view should show the
dark oval that used to float at the center of the back wall after the
reward lineup left. Return to the playground and check that the shadow
is back under the Toon.

Generate an anchored NPC, then send the same ID with an origin missing
from the current place. Check that there is no visible actor, retained
look or speech for that ID. Regenerate with a valid origin and expect
one active actor again.

## Photo Fun

Choose Photo Fun and verify that its playground, subjects and viewfinder
are present in play. Transition through reward, shop and leaving without
restarting. All three elements must be absent throughout those stages.
The next session must still create its subjects on entering play.
