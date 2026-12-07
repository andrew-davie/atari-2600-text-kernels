#pragma once

#include "text.h"

// GUESS, from David H. Ahl, BASIC Computer Games (Creative Computing, 1978):
// the listing as in github.com/coding-horror/basic-computer-games
// (41_Guess/guess.bas), in lower case. A marker (text.h) starts each
// program line on a new line; a line too long for the screen wraps.

#define LINE TEXT_MARK_PROPORTIONAL

const char guessBas[] =
    LINE "1 print tab(33);\"guess\""
    LINE "2 print tab(15);\"creative computing  morristown, new jersey\""
    LINE "3 print:print:print"
    LINE "4 print \"this is a number guessing game. i'll think\""
    LINE "5 print \"of a number between 1 and any limit you want.\""
    LINE "6 print \"then you have to guess what it is.\""
    LINE "7 print"
    LINE "8 print \"what limit do you want\";"
    LINE "9 input l"
    LINE "10 print"
    LINE "11 l1=int(log(l)/log(2))+1"
    LINE "12 print \"i'm thinking of a number between 1 and\";l"
    LINE "13 g=1"
    LINE "14 print \"now you try to guess what it is.\""
    LINE "15 m=int(l*rnd(1)+1)"
    LINE "20 input n"
    LINE "21 if n>0 then 25"
    LINE "22 gosub 70"
    LINE "23 goto 1"
    LINE "25 if n=m then 50"
    LINE "30 g=g+1"
    LINE "31 if n>m then 40"
    LINE "32 print \"too low. try a bigger answer.\""
    LINE "33 goto 20"
    LINE "40 print \"too high. try a smaller answer.\""
    LINE "42 goto 20"
    LINE "50 print \"that's it! you got it in\";g;\"tries.\""
    LINE "52 if g<l1 then 58"
    LINE "54 if g=l1 then 60"
    LINE "56 print \"you should have been able to get it in only\";l1"
    LINE "57 goto 65"
    LINE "58 print \"very \";"
    LINE "60 print \"good.\""
    LINE "65 gosub 70"
    LINE "66 goto 12"
    LINE "70 for h=1 to 5"
    LINE "71 print"
    LINE "72 next h"
    LINE "73 return"
    LINE "99 end"
    ;

#undef LINE

// EOF
