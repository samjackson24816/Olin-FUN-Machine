#pragma once
// Device IDs, copied from the tables in docs/pi-teensy-protocol.md (Make sure to update together)

namespace fun_core
{

namespace btn
{
constexpr int YES = 0;
constexpr int NO = 1;
constexpr int BLUE = 2;           // moves the hand (Armed Button)
constexpr int SPARE = 3;
constexpr int BIG_RED = 4;
constexpr int START = 5;
constexpr int GREEN = 6;          // inside the machine, pressed by the hand actuator
constexpr int DOLLAR_SWITCH = 7;  // dollar eater limit switch: a bill is going in
constexpr int COUNT = 8;
}

namespace hall
{
constexpr int PUNCH_LEVER = 0;  // Lever 1, big right lever (with the punch)
constexpr int DROP_LEVER = 1;   // Lever 2, small left lever that falls off (held by the magnet)
constexpr int COUNT = 2;
}

namespace slider
{
constexpr int COUNT = 3;
}

// lamps are also button lights but wired differently
namespace lamp
{
constexpr int BIG_RED = 0;
constexpr int START = 1;
constexpr int COUNT = 2;
}


namespace motor
{
constexpr int DOLLAR = 0;
constexpr int COUNT = 1;
}

namespace actuator
{
constexpr int PUNCH = 0;
constexpr int HAND = 1;
constexpr int COUNT = 2;
}

// Ship/shore switch positions (bonus input; the same numbers as fun_interfaces/ShipShore.msg)
namespace ship_shore
{
constexpr int OFF = 0;
constexpr int SHIP = 1;
constexpr int SHORE = 2;
}

// Presence levels: where is the person
namespace presence
{
constexpr int NOBODY = 0;
constexpr int NEARBY = 1;
constexpr int AT_MACHINE = 2;
}

}
