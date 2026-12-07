#pragma once

#include "text.h"

// If--, Rudyard Kipling, from Rewards and Fairies (1910), pages 181-182;
// public domain, transcribed on Wikisource. Dashes are written "--" as the
// font is ASCII. A marker (text.h) starts each verse line on a new line,
// keeping its indentation; a newline is a blank line between stanzas. A
// line too long for the screen wraps.

#define LINE TEXT_MARK_PROPORTIONAL

const char kiplingIf[] =
    LINE "If you can keep your head when all about you"
    LINE "  Are losing theirs and blaming it on you;"
    LINE "If you can trust yourself when all men doubt you,"
    LINE "  But make allowance for their doubting too:"
    LINE "If you can wait and not be tired by waiting,"
    LINE "  Or being lied about, don't deal in lies,"
    LINE "Or being hated don't give way to hating,"
    LINE "  And yet don't look too good, nor talk too wise;"
    "\n"
    LINE "If you can dream--and not make dreams your master;"
    LINE "  If you can think--and not make thoughts your aim,"
    LINE "If you can meet with Triumph and Disaster"
    LINE "  And treat those two impostors just the same:"
    LINE "If you can bear to hear the truth you've spoken"
    LINE "  Twisted by knaves to make a trap for fools,"
    LINE "Or watch the things you gave your life to, broken,"
    LINE "  And stoop and build 'em up with worn-out tools;"
    "\n"
    LINE "If you can make one heap of all your winnings"
    LINE "  And risk it on one turn of pitch-and-toss,"
    LINE "And lose, and start again at your beginnings"
    LINE "  And never breathe a word about your loss:"
    LINE "If you can force your heart and nerve and sinew"
    LINE "  To serve your turn long after they are gone,"
    LINE "And so hold on when there is nothing in you"
    LINE "  Except the Will which says to them: 'Hold on!'"
    "\n"
    LINE "If you can talk with crowds and keep your virtue,"
    LINE "  Or walk with Kings--nor lose the common touch,"
    LINE "If neither foes nor loving friends can hurt you,"
    LINE "  If all men count with you, but none too much:"
    LINE "If you can fill the unforgiving minute"
    LINE "  With sixty seconds' worth of distance run,"
    LINE "Yours is the Earth and everything that's in it,"
    LINE "  And--which is more--you'll be a Man, my son!";

#undef LINE
