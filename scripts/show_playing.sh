# Sourced by scripts/build.sh and scripts/pull_and_build.sh, not run.
#
# show_playing: true while the show is playing, i.e. its clip player or brain is running.
# Then a build must not take the CPU from the show's sound and video (a -j4 build made the
# audio choppy), so it runs throttled: idle priority, one package at a time, make -j2. With
# nothing playing (a reset waiting for its build, a deploy) a build runs at full speed.
show_playing() {
  pgrep -f '^[^ ]*/lib/(fun_hardware/clip_player_node|fun_core/brain)( |$)' > /dev/null 2>&1
}
