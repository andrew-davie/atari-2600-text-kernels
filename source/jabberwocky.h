#pragma once

#include "text.h"

// Jabberwocky, Lewis Carroll, 1871. Public domain. A newline ends a stanza
// (the text screen leaves a blank line after it); a marker (text.h) starts
// each line of verse on a new line without one. A line too long for the
// screen wraps.

#define LINE TEXT_MARK_PROPORTIONAL

const char jabberwocky[] =
    LINE "'Twas brillig, and the slithy toves"
    LINE "Did gyre and gimble in the wabe:"
    LINE "All mimsy were the borogoves,"
    LINE "And the mome raths outgrabe.\n"

    LINE "\"Beware the Jabberwock, my son!"
    LINE "The jaws that bite, the claws that catch!"
    LINE "Beware the Jubjub bird, and shun"
    LINE "The frumious Bandersnatch!\"\n"

    LINE "He took his vorpal sword in hand;"
    LINE "Long time the manxome foe he sought --"
    LINE "So rested he by the Tumtum tree"
    LINE "And stood awhile in thought.\n"

    LINE "And, as in uffish thought he stood,"
    LINE "The Jabberwock, with eyes of flame,"
    LINE "Came whiffling through the tulgey wood,"
    LINE "And burbled as it came!\n"

    LINE "One, two! One, two! And through and through"
    LINE "The vorpal blade went snicker-snack!"
    LINE "He left it dead, and with its head"
    LINE "He went galumphing back.\n"

    LINE "\"And hast thou slain the Jabberwock?"
    LINE "Come to my arms, my beamish boy!"
    LINE "O frabjous day! Callooh! Callay!\""
    LINE "He chortled in his joy.\n"

    LINE "'Twas brillig, and the slithy toves"
    LINE "Did gyre and gimble in the wabe:"
    LINE "All mimsy were the borogoves,"
    LINE "And the mome raths outgrabe.\n"

    LINE "Lewis Carroll, 1871\n"
    ;

#undef LINE

// EOF
