# **Code functionality needed**

This checklist was written mostly in the order stuff appears in the script

- [ ] Play mp3 files through speakers  
  - [ ] Be able to quickly switch cut off currently playing files and switch to new ones  
- [x] Control red LED in big red button <sub>2026-11-29</sub>
  - [ ] For the intro slowly pulse the LED in the big red button  
- [ ] Detect person nearby  
- [x] Control LED strip <sub>2026-11-29</sub>
  - [x] For startup I was thinking something like this but with twos instead of ones: [Lights Marquee Sticker by Kenworthy PAC \- Find & Share on GIPHY](https://media0.giphy.com/media/v1.Y2lkPTc5MGI3NjExMWIxcjl5NWFlejZnbWozZ245YW51ZXY2bW5hbnpsN3RibDVmeDl3YSZlcD12MV9pbnRlcm5hbF9naWZfYnlfaWQmY3Q9cw/kAYdC8Hec6NzblCKdB/giphy.gif) <sub>2026-12-01</sub>
  - [x] Light all LEDs green (dollar eater section) <sub>2026-12-01</sub>
  - [x] Light all LEDs green (Slider Section) <sub>2026-12-01</sub>
- [x] Control RGB button LEDs <sub>2026-11-29</sub>
  - [ ] For startup I was thinking flash random colors  
  - [ ] (used multiple times) Light up two of the RGB buttons. One green and one red  
  - [ ] For armed button, light up one of the RGB buttons blue  
- [x] Control start button LED <sub>2026-11-29</sub>
  - [ ] Again on startup maybe just flash it a little  
  - [ ] During reconciliation it gets lit up again  
- [ ] Control LED matrix  
  - [ ] Be able to display a 5 or 10 minute countdown on the display (that ticks down live)  
  - [ ] Display big red “REJECTED” text  
  - [ ] Display “STATUS :(” in blue  
- [x] Control Solenoid <sub>2026-11-29</sub>
  - [x] Just need to be able to activate it briefly to release marbles <sub>2026-12-01</sub>
- [ ] Play mp4 files (visuals on screen, audio through speakers)  
  - [ ] You may need to be able to cut off the playing of mp4 files abruptly and be able to quickly swap to playing a different one  
- [ ] Read hall effect sensors on each lever  
- [ ] Release the electromagnet holding on the lever  
  - [ ] During the lever falling off section have code to sense the hall effect sensor and release the electromagnet briefly  
- [ ] Read the dollar detection switch attached to the dollar eater  
- [ ] Activate the motor on the dollar eater  
  - [ ] When needed, read the dollar detector switch and run the motor for a few seconds. (the values, direction, and time need to be tuned later {you can check this box even without it tuned})  
- [x] Move linear actuator 1 (the one for the button pressing) <sub>2026-11-29</sub>
  - [ ] Implement the linear actuator behavior written in the section “Armed Button”  
- [x] Move linear actuator 2 (the one for the puncher) <sub>2026-11-29</sub>
  - [ ] Without the mechanism it can't be calibrated. I'd say check this if you can move it forward 4 inches and back 4 inches.  
- [x] Read the position of each slider <sub>2026-11-29</sub>
  - [ ]  Additional logic for choosing target slider position ranges based on current position  
- [ ] Crossfade different audio tracks based on slider position  
  - [ ] Yeah sorry this ones prolly gonna be hard  
- [x] Read input from keypad <sub>2026-11-29</sub>
  - [ ] I know ur gonna need some debounce logic  
- [ ] Cut together different audio/video tracks in order to recite numbers  
  - [ ] Logic to figure out how to say long numbers outloud  
  - [ ] Sorry this one's also probably hard so take this free check box once you complete it. 

# **Code Scene Checklist**

Once a scene is finished, check it off. A lot of scenes require further calibration. You can check off a scene even if it's not calibrated. Leave a comment though just so we know to come back to it

- [ ] Intro  
- [ ] Press the Button  
- [ ] Startup Sequence  
- [ ] A Big Problem  
- [ ] AUGHHH  
- [ ] Dollar Eater  
- [ ] Armed Button  
- [ ] The Punch  
- [ ] Sliders  
- [ ] Reconciliation

## Playback verification

The mpv backend implements MP3 and MP4 playback, rapid clip replacement, and independent volume control for background loops. Manual test media and a sample configuration are available. The MP3 and MP4 checklist items remain open until the ROS build includes the new playback modules and playback and switching are verified on the Pi. Slider crossfade still needs an end-to-end check.
