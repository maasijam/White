# Nimbus

**Note**: This is a bootloader app. In order to run this on the daisy you first need to install the Daisy bootloader. 

To install the bootloader on the Daisy: 

1. Connect to the Daisy as usual via the Web Programmer
2. Click the advanced button in the Programming Section 
3. Click "Flash Bootloader Image"

Once the bootloader has been programmed. You can load this program to the daisy by following the following steps:

1. Press reset on the daisy, the USR LED will briefly pulse
2. While the LED is pulsing, press boot to force the daisy to stay in the bootloader. The LED will blink rapidly to indicate you are staying in the bootloader.
3. The Daisy will now appear in the list of USB devices available (As either STM32 Firmware Update, or Daisy Bootloader) 
4. Once connected, you can click program as usual.

## Author

Ported by Gregor Noriskin to the Field from the port by Ben Sergentanis<br>
Ported by maasijam to the White from the port by Gregor Noriskin

Originally by Emilie Gillet

## Description

Nimbus is a port of Mutable Instrument's Clouds. Clouds is a granular
audio processor, specializing in making huge clouds of sound from even the tiniest source. Nimbus for White uses 9 knobs to control Clouds' parameters. 

Originally ported by Ben Sergentanis from [pichenettes/eurorack](https://github.com/pichenettes/eurorack)

## Controls

| Control | Description | Comment |
| --- | --- | --- |
| Knob 1 | Change Position Parameter | |
| Knob 2 | Change Size Parameter | |
| Knob 3 | Change  Parameter | |
| Knob 4 | Change DensityParameter | |
| Knob 5 | Change Texture Parameter | |
| Knob 6 | Change Dry/Wet Parameter | |
| Knob 7 | Change Stereo Spread Parameter | |
| Knob 8 | Change Feedback Parameter | |
| Knob 9 | Change Reverb Parameter | |
| Knob 10 | Change Input Level | |
| SW 1 | Toggle Freeze | Lit when on |
| SW 2 | Navigate to next Playback Mode | |
| SW 3 | Navigate to previous Playback Mode | |
| SW 4 | Toggle Silence | Lit when on |
| SW 5 | Toggle Bypass | Lit when bypassed |
| SW 6 | Navigate to next Playback Quality | |
| SW 3 | Navigate to previous Playback Quality | |
| SW 8 | Toggle Shift | Lit when on |
| Toggle1 up | Hold to map and unmap parameter to CV4 | Only one parameter can be mapped or unmapped for each key press |
| Toggle1 down | Toggle Shift | Lit when on |
| Toggle2 up | Select 16 bit Stereo Playback Quality | |
| Toggle2 down | Select 16 bit Mono Playback Quality | |
| Gate In 1 | Cloud Gate In | |
| CV In 1 | Freeze Gate In | Triggers at 3.5V |
| Audio In 1 | Left In 1 | |
| Audio In 2 | Right In 1 | |
| Audio Out 1 | Left Out 1 | |
| Audio Out 2 | Right Out 1 | |


#### Freeze

Freeze can be forced on by hitting the switch 1. Freeze will stay on until the switch is hit again or if CV1 is connected and a voltage below 3.5v is detected.

#### Mode

You can select from Nimbus' four alternate modes here. These are:

- Granular
- Pitch Shift / Time Stretch
- Looping Delay
- Spectral Processor

Refer to the [Clouds Manual](https://mutable-instruments.net/modules/clouds/manual/) section on "The Infamous Alternate Modes".  

#### Quality

You can also select from four quality / mono stereo modes. These are:

- 16 bit Stereo
- 16 bit Mono
- 8bit u-law Stereo
- 8bit u-law Mono

Refer to the [Clouds Manual](https://mutable-instruments.net/modules/clouds/manual/) section on "Audio Quality".

#### CV In to Parameter Mapping

You can modulate any or all of the 9 Nimbus parameters with CV In 2, 3, and 4 (1 is reserved for Freeze). To map a parameter just hold down the key associated with the CV  you wish to map and then move the knob associated with the parameter. The CV mapping keys are not lit but will be when you hold them down. Once you have finished mapping a parameter, release the key. You can only map or unmap  one parameter for each hold of the key. To unmap a parameter just press the key again and move the knob. When a parameter is mapped, input from the knob is ignored and the LED will be dark. The display will still show changes in the parameter values though. You can see which parameters are currently mapped by navigating to each of the CV mapping pages.
