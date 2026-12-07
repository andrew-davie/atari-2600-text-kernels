#pragma once

#include "text.h"

// spell.py, Peter Norvig's spelling corrector (MIT licence, copyright
// 2007-2016 Peter Norvig): the corrector, without its test code, as in
// github.com/norvig/pytudes (py/spell.py), trailing spaces trimmed. A marker
// (text.h) starts each source line on a new line, keeping its indentation;
// a newline is a blank line. A line too long for the screen wraps.

#define LINE TEXT_MARK_PROPORTIONAL

const char spellPy[] =
    LINE "\"\"\"Spelling Corrector in Python 3; see http://norvig.com/spell-correct.html"
    "\n"
    LINE "Copyright (c) 2007-2016 Peter Norvig"
    LINE "MIT license: www.opensource.org/licenses/mit-license.php"
    LINE "\"\"\""
    "\n"
    LINE "################ Spelling Corrector"
    "\n"
    LINE "import re"
    LINE "from collections import Counter"
    "\n"
    LINE "def words(text): return re.findall(r'\\w+', text.lower())"
    "\n"
    LINE "WORDS = Counter(words(open('big.txt').read()))"
    "\n"
    LINE "def P(word, N=sum(WORDS.values())):"
    LINE "    \"Probability of `word`.\""
    LINE "    return WORDS[word] / N"
    "\n"
    LINE "def correction(word):"
    LINE "    \"Most probable spelling correction for word.\""
    LINE "    return max(candidates(word), key=P)"
    "\n"
    LINE "def candidates(word):"
    LINE "    \"Generate possible spelling corrections for word.\""
    LINE "    return (known([word]) or known(edits1(word)) or known(edits2(word)) or [word])"
    "\n"
    LINE "def known(words):"
    LINE "    \"The subset of `words` that appear in the dictionary of WORDS.\""
    LINE "    return set(w for w in words if w in WORDS)"
    "\n"
    LINE "def edits1(word):"
    LINE "    \"All edits that are one edit away from `word`.\""
    LINE "    letters    = 'abcdefghijklmnopqrstuvwxyz'"
    LINE "    splits     = [(word[:i], word[i:])    for i in range(len(word) + 1)]"
    LINE "    deletes    = [L + R[1:]               for L, R in splits if R]"
    LINE "    transposes = [L + R[1] + R[0] + R[2:] for L, R in splits if len(R)>1]"
    LINE "    replaces   = [L + c + R[1:]           for L, R in splits if R for c in letters]"
    LINE "    inserts    = [L + c + R               for L, R in splits for c in letters]"
    LINE "    return set(deletes + transposes + replaces + inserts)"
    "\n"
    LINE "def edits2(word):"
    LINE "    \"All edits that are two edits away from `word`.\""
    LINE "    return (e2 for e1 in edits1(word) for e2 in edits1(e1))"
    ;

#undef LINE

// EOF
