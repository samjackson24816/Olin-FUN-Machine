# Text on the HDMI screen (topic /screen/text), shown like a caption: white letters with a
# dark outline, bottom centre, on top of whatever plays (videos, pictures, the black idle
# screen). It is not part of any clip: it stays up through clip changes until the next message.
# The brain sends these (Machine::screen_text) as pointers for the visitor, e.g. "Sliders".
#
# The topic is latched (reliable, transient local, depth 1), so a clip_player that starts
# later still shows the current text. Subscribe with the same QoS.

string text   # "" = no text. A newline character starts a new line.
