# Play a short sound effect on top of the clip (e.g. the Armed Button's button noise).
# It does not stop the clip from the PlayClip action, nor any /audio/loop.
#
# Rules for the player:
#  - One sound effect at a time: a new one cuts off the one still playing.
#  - A clip ID with several takes (a list in clips.yaml) picks one at random, never the same
#    one twice in a row, like PlayClip.
#  - Nothing reports when it ends.

string clip_id   # e.g. "ab_button", mapped to a file like PlayClip
