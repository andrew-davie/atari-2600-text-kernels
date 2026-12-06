#pragma once

// ********** Begin Controller API **********
#define BitCleared(value, bit) (!(value & (1 << bit)))
#define JoyPressed(mask) (!(swcha & mask))
#define JoyChanged(mask) ((swcha & mask) != (swcha_prev & mask))

#define Joy0_Right JoyPressed(0x80)
#define Joy0_Right_Changed JoyChanged(0x80)
#define Joy0_Left JoyPressed(0x40)
#define Joy0_Left_Changed JoyChanged(0x40)
#define Joy0_Down JoyPressed(0x20)
#define Joy0_Down_Changed JoyChanged(0x20)
#define Joy0_Up JoyPressed(0x10)
#define Joy0_Up_Changed JoyChanged(0x10)

#define Joy0_Fire BitCleared(inpt4, 7)
#define Joy0_Fire_Changed (BitCleared(inpt4, 7) != BitCleared(inpt4_prev, 7))

#define Joy1_Right JoyPressed(0x8)
#define Joy1_Right_Changed JoyChanged(0x8)
#define Joy1_Left JoyPressed(0x4)
#define Joy1_Left_Changed JoyChanged(0x4)
#define Joy1_Down JoyPressed(0x2)
#define Joy1_Down_Changed JoyChanged(0x2)
#define Joy1_Up JoyPressed(0x1)
#define Joy1_Up_Changed JoyChanged(0x1)

#define Joy1_Fire BitCleared(inpt5, 7)
#define Joy1_Fire_Changed (BitCleared(inpt5, 7) != BitCleared(inpt5_prev, 7))

// Console switches (SWCHB) - active low
#define Select_Pressed (!(swchb & 0x02))
#define Select_Changed ((swchb & 0x02) != (swchb_prev & 0x02))
#define Reset_Pressed (!(swchb & 0x01))
#define Left_Difficulty_A ((swchb & 0x40) != 0) // P0 difficulty switch: A (pro) = set

// EOF
